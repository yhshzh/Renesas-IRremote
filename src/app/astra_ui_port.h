#ifndef APP_ASTRA_UI_PORT_H_
#define APP_ASTRA_UI_PORT_H_

#include <stdint.h>

enum class AstraUiButtonEvent : uint8_t
{
    Next,
    Previous,
    Confirm,
    Back,
};

struct AstraUiPortStatus
{
    bool ready;
    bool spi_open;
    uint32_t init_count;
    uint32_t spi_write_count;
    uint32_t spi_error_count;
    uint32_t spi_timeout_count;
    uint32_t last_spi_error;
    uint32_t next_event_count;
    uint32_t previous_event_count;
    uint32_t confirm_event_count;
    uint32_t back_event_count;
};

bool astra_ui_port_begin();
void astra_ui_port_poll_buttons();
bool astra_ui_port_take_event(AstraUiButtonEvent event);
void astra_ui_port_status(AstraUiPortStatus *out);
const uint8_t *astra_ui_port_main_font();
uint16_t astra_ui_port_text_width(const char *text);
void astra_ui_port_draw_text(float x, float y, const char *text);

#endif
