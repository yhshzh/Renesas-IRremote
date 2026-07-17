#include "Arduino.h"

#include <algorithm>
#include <ctype.h>

namespace
{
bool g_dwt_started = false;
uint32_t g_last_cycle_count = 0U;
uint32_t g_micros_cycle_remainder = 0U;
uint32_t g_millis_cycle_remainder = 0U;
uint32_t g_micros_count = 0U;
uint32_t g_millis_count = 0U;
uint32_t g_cycles_per_usec = 1U;
uint32_t g_cycles_per_msec = 1U;

void start_cycle_counter()
{
    if (g_dwt_started)
    {
        return;
    }

#if (__CORTEX_M >= 3)
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    g_last_cycle_count = DWT->CYCCNT;
    g_cycles_per_usec = std::max(SystemCoreClock / 1000000UL, 1UL);
    g_cycles_per_msec = std::max(SystemCoreClock / 1000UL, 1UL);
#endif
    g_dwt_started = true;
}

void update_time_counters()
{
#if (__CORTEX_M >= 3)
    const uint32_t current_cycles = DWT->CYCCNT;
    const uint32_t elapsed_cycles = current_cycles - g_last_cycle_count;
    g_last_cycle_count = current_cycles;

    g_micros_count += elapsed_cycles / g_cycles_per_usec;
    g_micros_cycle_remainder += elapsed_cycles % g_cycles_per_usec;
    if (g_micros_cycle_remainder >= g_cycles_per_usec)
    {
        g_micros_cycle_remainder -= g_cycles_per_usec;
        g_micros_count++;
    }

    g_millis_count += elapsed_cycles / g_cycles_per_msec;
    g_millis_cycle_remainder += elapsed_cycles % g_cycles_per_msec;
    if (g_millis_cycle_remainder >= g_cycles_per_msec)
    {
        g_millis_cycle_remainder -= g_cycles_per_msec;
        g_millis_count++;
    }
#endif
}

uint32_t time_counter(bool milliseconds)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    start_cycle_counter();
    update_time_counters();
    const uint32_t value = milliseconds ? g_millis_count : g_micros_count;
    if (0U == primask)
    {
        __enable_irq();
    }
    return value;
}

bsp_io_port_pin_t to_fsp_pin(uint16_t pin)
{
    return static_cast<bsp_io_port_pin_t>(pin);
}
}

HardwareSerial Serial;

int irremote_ra_strcasecmp(const char * lhs, const char * rhs)
{
    if (lhs == rhs)
    {
        return 0;
    }

    if (lhs == NULL)
    {
        return -1;
    }

    if (rhs == NULL)
    {
        return 1;
    }

    while (*lhs && *rhs)
    {
        const int left = tolower(static_cast<unsigned char>(*lhs));
        const int right = tolower(static_cast<unsigned char>(*rhs));

        if (left != right)
        {
            return left - right;
        }

        lhs++;
        rhs++;
    }

    return tolower(static_cast<unsigned char>(*lhs)) -
           tolower(static_cast<unsigned char>(*rhs));
}

void pinMode(uint16_t pin, uint8_t mode)
{
    uint32_t cfg = IOPORT_CFG_PORT_DIRECTION_INPUT;

    if (mode == OUTPUT)
    {
        cfg = IOPORT_CFG_PORT_DIRECTION_OUTPUT | IOPORT_CFG_PORT_OUTPUT_LOW | IOPORT_CFG_DRIVE_HIGH;
    }
    else if (mode == INPUT_PULLUP)
    {
        cfg = IOPORT_CFG_PORT_DIRECTION_INPUT | IOPORT_CFG_PULLUP_ENABLE;
    }

    (void) R_IOPORT_PinCfg(&g_ioport_ctrl, to_fsp_pin(pin), cfg);
}

void digitalWrite(uint16_t pin, uint8_t value)
{
    (void) R_IOPORT_PinWrite(&g_ioport_ctrl,
                             to_fsp_pin(pin),
                             value ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
}

int digitalRead(uint16_t pin)
{
    bsp_io_level_t value = BSP_IO_LEVEL_LOW;
    (void) R_IOPORT_PinRead(&g_ioport_ctrl, to_fsp_pin(pin), &value);
    return (value == BSP_IO_LEVEL_HIGH) ? HIGH : LOW;
}

uint32_t micros(void)
{
#if (__CORTEX_M >= 3)
    return time_counter(false);
#else
    return 0;
#endif
}

uint32_t millis(void)
{
#if (__CORTEX_M >= 3)
    return time_counter(true);
#else
    return 0;
#endif
}

void delayMicroseconds(uint32_t usec)
{
    R_BSP_SoftwareDelay(usec, BSP_DELAY_UNITS_MICROSECONDS);
}

void delay(uint32_t msec)
{
    R_BSP_SoftwareDelay(msec, BSP_DELAY_UNITS_MILLISECONDS);
}

void yield(void)
{
}
