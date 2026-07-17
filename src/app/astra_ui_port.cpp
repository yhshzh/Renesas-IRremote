#include "app/astra_ui_port.h"

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "Arduino.h"
#include "app/app_board_config.h"
#include "hal/hal.h"
#include "hal_data.h"
#include "u8g2.h"

extern "C" const uint8_t u8g2_font_ra4m2_cn[];

namespace
{
constexpr uint32_t kSpiTimeoutMs = 50U;
constexpr uint32_t kSpiPollDelayUs = 10U;
constexpr uint32_t kSpiPollLimit = (kSpiTimeoutMs * 1000U) / kSpiPollDelayUs;
constexpr uint32_t kDebounceMs = 12U;
constexpr uint32_t kLongPressMs = 420U;
constexpr uint32_t kNavigationRepeatMs = 150U;

volatile bool g_spi_done = false;
volatile bool g_spi_error = false;
volatile bool g_spi_recovery_required = false;
uint32_t g_init_count = 0U;
uint32_t g_spi_write_count = 0U;
uint32_t g_spi_error_count = 0U;
uint32_t g_spi_timeout_count = 0U;
uint32_t g_last_spi_error = 0U;
uint32_t g_next_event_count = 0U;
uint32_t g_previous_event_count = 0U;
uint32_t g_confirm_event_count = 0U;
uint32_t g_back_event_count = 0U;

enum EventMask : uint8_t
{
    kEventNext = 1U << 0U,
    kEventPrevious = 1U << 1U,
    kEventConfirm = 1U << 2U,
    kEventBack = 1U << 3U,
};

struct KeyState
{
    bsp_io_port_pin_t pin;
    bool raw_pressed;
    bool stable_pressed;
    bool long_sent;
    uint32_t changed_ms;
    uint32_t pressed_ms;
};

KeyState g_select_key = {APP_KEY_SELECT_PIN, false, false, false, 0U, 0U};
KeyState g_confirm_key = {APP_KEY_CONFIRM_PIN, false, false, false, 0U, 0U};
KeyState g_back_key = {APP_KEY_BACK_PIN, false, false, false, 0U, 0U};
uint8_t g_pending_events = 0U;

void pin_write(bsp_io_port_pin_t pin, bsp_io_level_t level)
{
    (void) g_ioport.p_api->pinWrite(g_ioport.p_ctrl, pin, level);
}

bool pin_pressed(bsp_io_port_pin_t pin)
{
    bsp_io_level_t level = BSP_IO_LEVEL_HIGH;
    (void) g_ioport.p_api->pinRead(g_ioport.p_ctrl, pin, &level);
    return level == APP_KEY_ACTIVE_LEVEL;
}

void set_event(EventMask event)
{
    if (kEventNext == event)
    {
        g_next_event_count++;
    }
    else if (kEventPrevious == event)
    {
        g_previous_event_count++;
    }
    else if (kEventConfirm == event)
    {
        g_confirm_event_count++;
    }
    else if (kEventBack == event)
    {
        g_back_event_count++;
    }
    g_pending_events = static_cast<uint8_t>(g_pending_events | event);
}

void init_key(KeyState *key)
{
    if (NULL == key)
    {
        return;
    }

    const uint32_t now = millis();
    key->raw_pressed = pin_pressed(key->pin);
    key->stable_pressed = key->raw_pressed;
    key->long_sent = false;
    key->changed_ms = now;
    key->pressed_ms = key->stable_pressed ? now : 0U;
}

void scan_key(KeyState *key, EventMask click_event, EventMask long_event)
{
    if (NULL == key)
    {
        return;
    }

    const uint32_t now = millis();
    const bool raw = pin_pressed(key->pin);
    if (raw != key->raw_pressed)
    {
        key->raw_pressed = raw;
        key->changed_ms = now;
        return;
    }

    if ((now - key->changed_ms) < kDebounceMs)
    {
        return;
    }

    if (raw != key->stable_pressed)
    {
        const bool was_long_sent = key->long_sent;
        key->stable_pressed = raw;
        if (raw)
        {
            key->long_sent = false;
            key->pressed_ms = now;
        }
        else if (!was_long_sent)
        {
            set_event(click_event);
        }
        return;
    }

    if (key->stable_pressed && !key->long_sent && ((now - key->pressed_ms) >= kLongPressMs))
    {
        key->long_sent = true;
        set_event(long_event);
    }
}

void scan_navigation_key(KeyState *key, EventMask event)
{
    if (NULL == key)
    {
        return;
    }

    const uint32_t now = millis();
    const bool raw = pin_pressed(key->pin);
    if (raw != key->raw_pressed)
    {
        key->raw_pressed = raw;
        key->changed_ms = now;
        return;
    }

    if ((now - key->changed_ms) < kDebounceMs)
    {
        return;
    }

    if (raw != key->stable_pressed)
    {
        key->stable_pressed = raw;
        key->long_sent = false;
        if (raw)
        {
            key->pressed_ms = now;
            set_event(event);
        }
        else
        {
            key->pressed_ms = 0U;
        }
        return;
    }

    if (key->stable_pressed && ((now - key->pressed_ms) >= kNavigationRepeatMs))
    {
        key->pressed_ms = now;
        set_event(event);
    }
}

int16_t round_i16(float value)
{
    return static_cast<int16_t>(value + ((value >= 0.0f) ? 0.5f : -0.5f));
}

bool spi_write(const uint8_t *data, size_t length)
{
    if ((NULL == data) || (0U == length))
    {
        return true;
    }

    g_spi_done = false;
    g_spi_error = false;
    g_spi_write_count++;
    g_last_spi_error = 0U;
    const fsp_err_t err = APP_OLED_SPI_INSTANCE.p_api->write(APP_OLED_SPI_INSTANCE.p_ctrl,
                                                             data,
                                                             static_cast<uint32_t>(length),
                                                             SPI_BIT_WIDTH_8_BITS);
    if (FSP_SUCCESS != err)
    {
        g_spi_error_count++;
        g_last_spi_error = static_cast<uint32_t>(err);
        g_spi_recovery_required = true;
        return false;
    }

    uint32_t polls = 0U;
    while (!g_spi_done && (polls < kSpiPollLimit))
    {
        R_BSP_SoftwareDelay(kSpiPollDelayUs, BSP_DELAY_UNITS_MICROSECONDS);
        polls++;
    }

    if (!g_spi_done)
    {
        g_spi_timeout_count++;
        g_last_spi_error = 0xFFFFFFFFUL;
        g_spi_recovery_required = true;
        return false;
    }

    if (g_spi_error)
    {
        g_spi_error_count++;
        g_last_spi_error = 0xFFFFFFFEUL;
        g_spi_recovery_required = true;
    }
    return !g_spi_error;
}

class AstraRa4m2Hal : public HAL
{
public:
    AstraRa4m2Hal() :
        canvas_(),
        ready_(false),
        spi_open_(false)
    {
    }

    std::string type() override
    {
        return "RA4M2";
    }

    void init() override
    {
        g_init_count++;
        ready_ = false;
        g_spi_recovery_required = false;
        g_pending_events = 0U;
        config.screenWeight = APP_OLED_WIDTH;
        config.screenHeight = APP_OLED_HEIGHT;
        config.screenBright = 255.0f;

        fsp_err_t err = APP_OLED_SPI_INSTANCE.p_api->open(APP_OLED_SPI_INSTANCE.p_ctrl,
                                                          APP_OLED_SPI_INSTANCE.p_cfg);
        if ((FSP_SUCCESS == err) || (FSP_ERR_ALREADY_OPEN == err))
        {
            spi_open_ = true;
        }
        else
        {
            spi_open_ = false;
            return;
        }

        pin_write(APP_OLED_CS_PIN, BSP_IO_LEVEL_HIGH);
        pin_write(APP_OLED_RESET_PIN, BSP_IO_LEVEL_LOW);
        R_BSP_SoftwareDelay(100U, BSP_DELAY_UNITS_MILLISECONDS);
        pin_write(APP_OLED_RESET_PIN, BSP_IO_LEVEL_HIGH);
        R_BSP_SoftwareDelay(20U, BSP_DELAY_UNITS_MILLISECONDS);

        u8g2_Setup_ssd1306_128x64_noname_f(&canvas_, U8G2_R0, byte_callback, gpio_delay_callback);
        u8g2_InitDisplay(&canvas_);
        u8g2_SetPowerSave(&canvas_, 0U);
        u8g2_SetFontMode(&canvas_, 1U);
        u8g2_SetFontDirection(&canvas_, 0U);
        u8g2_SetFont(&canvas_, u8g2_font_ra4m2_cn);
        u8g2_ClearBuffer(&canvas_);
        u8g2_SendBuffer(&canvas_);

        init_key(&g_select_key);
        init_key(&g_confirm_key);
        init_key(&g_back_key);
        ready_ = true;
    }

    bool ready() const
    {
        return ready_;
    }

    bool spi_open() const
    {
        return spi_open_;
    }

    uint16_t text_width(const char *text)
    {
        return (NULL == text) ? 0U : u8g2_GetUTF8Width(&canvas_, text);
    }

    void draw_text(float x, float y, const char *text)
    {
        if (NULL != text)
        {
            u8g2_DrawUTF8(&canvas_, round_i16(x), round_i16(y), text);
        }
    }

    void *_getCanvasBuffer() override
    {
        return u8g2_GetBufferPtr(&canvas_);
    }

    unsigned char _getBufferTileHeight() override
    {
        return u8g2_GetBufferTileHeight(&canvas_);
    }

    unsigned char _getBufferTileWidth() override
    {
        return u8g2_GetBufferTileWidth(&canvas_);
    }

    void _canvasUpdate() override
    {
        if (!ready_)
        {
            return;
        }

        if (g_spi_recovery_required)
        {
            (void) APP_OLED_SPI_INSTANCE.p_api->close(APP_OLED_SPI_INSTANCE.p_ctrl);
            spi_open_ = false;
            R_BSP_SoftwareDelay(1U, BSP_DELAY_UNITS_MILLISECONDS);
            const fsp_err_t err = APP_OLED_SPI_INSTANCE.p_api->open(APP_OLED_SPI_INSTANCE.p_ctrl,
                                                                    APP_OLED_SPI_INSTANCE.p_cfg);
            if ((FSP_SUCCESS != err) && (FSP_ERR_ALREADY_OPEN != err))
            {
                g_last_spi_error = static_cast<uint32_t>(err);
                return;
            }
            spi_open_ = true;
            g_spi_done = false;
            g_spi_error = false;
            g_spi_recovery_required = false;

            pin_write(APP_OLED_CS_PIN, BSP_IO_LEVEL_HIGH);
            pin_write(APP_OLED_RESET_PIN, BSP_IO_LEVEL_LOW);
            R_BSP_SoftwareDelay(2U, BSP_DELAY_UNITS_MILLISECONDS);
            pin_write(APP_OLED_RESET_PIN, BSP_IO_LEVEL_HIGH);
            R_BSP_SoftwareDelay(5U, BSP_DELAY_UNITS_MILLISECONDS);
            u8g2_InitDisplay(&canvas_);
            u8g2_SetPowerSave(&canvas_, 0U);
            if (g_spi_recovery_required)
            {
                return;
            }
        }

        u8g2_SendBuffer(&canvas_);
    }

    void _canvasClear() override
    {
        u8g2_ClearBuffer(&canvas_);
    }

    void _setFont(const unsigned char *font) override
    {
        u8g2_SetFontMode(&canvas_, 1U);
        u8g2_SetFontDirection(&canvas_, 0U);
        u8g2_SetFont(&canvas_, (NULL == font) ? u8g2_font_ra4m2_cn : font);
    }

    unsigned char _getFontWidth(std::string &text) override
    {
        return static_cast<unsigned char>(u8g2_GetUTF8Width(&canvas_, text.c_str()));
    }

    unsigned char _getFontHeight() override
    {
        return u8g2_GetMaxCharHeight(&canvas_);
    }

    void _setDrawType(unsigned char type) override
    {
        u8g2_SetDrawColor(&canvas_, type);
    }

    void _drawPixel(float x, float y) override
    {
        u8g2_DrawPixel(&canvas_, round_i16(x), round_i16(y));
    }

    void _drawEnglish(float x, float y, const std::string &text) override
    {
        u8g2_DrawStr(&canvas_, round_i16(x), round_i16(y), text.c_str());
    }

    void _drawChinese(float x, float y, const std::string &text) override
    {
        u8g2_DrawUTF8(&canvas_, round_i16(x), round_i16(y), text.c_str());
    }

    void _drawVDottedLine(float x, float y, float h) override
    {
        const int16_t xi = round_i16(x);
        const int16_t yi = round_i16(y);
        const int16_t hi = round_i16(h);
        for (int16_t i = 0; i < hi; i++)
        {
            if ((i % 8) >= 3)
            {
                u8g2_DrawPixel(&canvas_, xi, static_cast<int16_t>(yi + i));
            }
        }
    }

    void _drawHDottedLine(float x, float y, float l) override
    {
        const int16_t xi = round_i16(x);
        const int16_t yi = round_i16(y);
        const int16_t li = round_i16(l);
        for (int16_t i = 0; i < li; i++)
        {
            if ((i % 8) >= 3)
            {
                u8g2_DrawPixel(&canvas_, static_cast<int16_t>(xi + i), yi);
            }
        }
    }

    void _drawVLine(float x, float y, float h) override
    {
        u8g2_DrawVLine(&canvas_, round_i16(x), round_i16(y), round_i16(h));
    }

    void _drawHLine(float x, float y, float l) override
    {
        u8g2_DrawHLine(&canvas_, round_i16(x), round_i16(y), round_i16(l));
    }

    void _drawBMP(float x, float y, float w, float h, const unsigned char *bitmap) override
    {
        u8g2_DrawXBMP(&canvas_, round_i16(x), round_i16(y), round_i16(w), round_i16(h), bitmap);
    }

    void _drawBox(float x, float y, float w, float h) override
    {
        u8g2_DrawBox(&canvas_, round_i16(x), round_i16(y), round_i16(w), round_i16(h));
    }

    void _drawRBox(float x, float y, float w, float h, float r) override
    {
        u8g2_DrawRBox(&canvas_, round_i16(x), round_i16(y), round_i16(w), round_i16(h), round_i16(r));
    }

    void _drawFrame(float x, float y, float w, float h) override
    {
        u8g2_DrawFrame(&canvas_, round_i16(x), round_i16(y), round_i16(w), round_i16(h));
    }

    void _drawRFrame(float x, float y, float w, float h, float r) override
    {
        u8g2_DrawRFrame(&canvas_, round_i16(x), round_i16(y), round_i16(w), round_i16(h), round_i16(r));
    }

    void _delay(unsigned long millis_to_wait) override
    {
        R_BSP_SoftwareDelay(static_cast<uint32_t>(millis_to_wait), BSP_DELAY_UNITS_MILLISECONDS);
    }

    unsigned long _millis() override
    {
        return millis();
    }

    unsigned long _getTick() override
    {
        return millis();
    }

    unsigned long _getRandomSeed() override
    {
        return millis();
    }

    bool _getKey(key::KEY_INDEX key_index) override
    {
        if (key::KEY_0 == key_index)
        {
            return g_select_key.stable_pressed;
        }
        if (key::KEY_1 == key_index)
        {
            return g_confirm_key.stable_pressed;
        }
        return false;
    }

private:
    static unsigned char byte_callback(u8x8_t *u8x8, unsigned char msg, unsigned char arg_int, void *arg_ptr)
    {
        (void) u8x8;

        switch (msg)
        {
            case U8X8_MSG_BYTE_SEND:
                return spi_write(static_cast<const uint8_t *>(arg_ptr), arg_int) ? 1U : 0U;
            case U8X8_MSG_BYTE_SET_DC:
                pin_write(APP_OLED_DC_PIN, arg_int ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
                return 1U;
            case U8X8_MSG_BYTE_INIT:
                pin_write(APP_OLED_CS_PIN, BSP_IO_LEVEL_HIGH);
                return 1U;
            case U8X8_MSG_BYTE_START_TRANSFER:
                pin_write(APP_OLED_CS_PIN, BSP_IO_LEVEL_LOW);
                return 1U;
            case U8X8_MSG_BYTE_END_TRANSFER:
                pin_write(APP_OLED_CS_PIN, BSP_IO_LEVEL_HIGH);
                return 1U;
            default:
                return 0U;
        }
    }

    static unsigned char gpio_delay_callback(u8x8_t *u8x8, unsigned char msg, unsigned char arg_int, void *arg_ptr)
    {
        (void) u8x8;
        (void) arg_ptr;

        switch (msg)
        {
            case U8X8_MSG_GPIO_AND_DELAY_INIT:
                return 1U;
            case U8X8_MSG_DELAY_MILLI:
                R_BSP_SoftwareDelay(arg_int, BSP_DELAY_UNITS_MILLISECONDS);
                return 1U;
            case U8X8_MSG_GPIO_RESET:
                pin_write(APP_OLED_RESET_PIN, arg_int ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
                return 1U;
            case U8X8_MSG_GPIO_DC:
                pin_write(APP_OLED_DC_PIN, arg_int ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
                return 1U;
            case U8X8_MSG_GPIO_CS:
                pin_write(APP_OLED_CS_PIN, arg_int ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
                return 1U;
            default:
                return 1U;
        }
    }

    u8g2_t canvas_;
    bool ready_;
    bool spi_open_;
};

AstraRa4m2Hal g_hal;

EventMask mask_for_event(AstraUiButtonEvent event)
{
    switch (event)
    {
        case AstraUiButtonEvent::Next:
            return kEventNext;
        case AstraUiButtonEvent::Previous:
            return kEventPrevious;
        case AstraUiButtonEvent::Confirm:
            return kEventConfirm;
        case AstraUiButtonEvent::Back:
        default:
            return kEventBack;
    }
}
}

extern "C" void spi_callback(spi_callback_args_t *p_args)
{
    if (NULL == p_args)
    {
        return;
    }

    if (SPI_EVENT_TRANSFER_COMPLETE == p_args->event)
    {
        g_spi_done = true;
    }
    else
    {
        g_spi_error = true;
        g_spi_done = true;
    }
}

bool astra_ui_port_begin()
{
    if (!HAL::check())
    {
        (void) HAL::inject(&g_hal);
    }
    else if (!g_hal.ready())
    {
        g_hal.init();
    }
    return g_hal.ready();
}

void astra_ui_port_poll_buttons()
{
    scan_navigation_key(&g_select_key, kEventPrevious);
    scan_key(&g_confirm_key, kEventConfirm, kEventBack);
    scan_navigation_key(&g_back_key, kEventNext);
}

bool astra_ui_port_take_event(AstraUiButtonEvent event)
{
    const EventMask mask = mask_for_event(event);
    if (0U == (g_pending_events & mask))
    {
        return false;
    }

    g_pending_events = static_cast<uint8_t>(g_pending_events & ~mask);
    return true;
}

void astra_ui_port_status(AstraUiPortStatus *out)
{
    if (NULL == out)
    {
        return;
    }

    out->ready = g_hal.ready();
    out->spi_open = g_hal.spi_open();
    out->init_count = g_init_count;
    out->spi_write_count = g_spi_write_count;
    out->spi_error_count = g_spi_error_count;
    out->spi_timeout_count = g_spi_timeout_count;
    out->last_spi_error = g_last_spi_error;
    out->next_event_count = g_next_event_count;
    out->previous_event_count = g_previous_event_count;
    out->confirm_event_count = g_confirm_event_count;
    out->back_event_count = g_back_event_count;
}

const uint8_t *astra_ui_port_main_font()
{
    return u8g2_font_ra4m2_cn;
}

uint16_t astra_ui_port_text_width(const char *text)
{
    return g_hal.text_width(text);
}

void astra_ui_port_draw_text(float x, float y, const char *text)
{
    g_hal.draw_text(x, y, text);
}
