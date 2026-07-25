#include <stdio.h>

#include "Arduino.h"
#include "ir_ra4m2_gpt_carrier.h"
#include "r_gpt.h"

namespace
{
struct FakeTimer
{
    int start_failures;
    int reset_failures;
    int period_failures;
    unsigned int start_calls;
    unsigned int stop_calls;
    unsigned int reset_calls;
};

FakeTimer g_timer = {};

fsp_err_t fake_open(void *, const void *)
{
    return FSP_SUCCESS;
}

fsp_err_t fake_stop(void *)
{
    g_timer.stop_calls++;
    return FSP_SUCCESS;
}

fsp_err_t fake_reset(void *)
{
    g_timer.reset_calls++;
    if (g_timer.reset_failures > 0)
    {
        g_timer.reset_failures--;
        return FSP_ERR_INVALID_STATE;
    }
    return FSP_SUCCESS;
}

fsp_err_t fake_info_get(void *, timer_info_t *info)
{
    if (NULL == info)
    {
        return FSP_ERR_INVALID_STATE;
    }
    info->clock_frequency = 48000000U;
    return FSP_SUCCESS;
}

fsp_err_t fake_period_set(void *, uint32_t)
{
    if (g_timer.period_failures > 0)
    {
        g_timer.period_failures--;
        return FSP_ERR_INVALID_STATE;
    }
    return FSP_SUCCESS;
}

fsp_err_t fake_duty_set(void *, uint32_t, gpt_io_pin_t)
{
    return FSP_SUCCESS;
}

fsp_err_t fake_start(void *)
{
    g_timer.start_calls++;
    if (g_timer.start_failures > 0)
    {
        g_timer.start_failures--;
        return FSP_ERR_INVALID_STATE;
    }
    return FSP_SUCCESS;
}

const timer_api_t g_timer_api = {
    fake_open,
    fake_stop,
    fake_reset,
    fake_info_get,
    fake_period_set,
    fake_duty_set,
    fake_start,
};

void reset_fake(void)
{
    g_timer.start_failures = 0;
    g_timer.reset_failures = 0;
    g_timer.period_failures = 0;
    g_timer.start_calls = 0U;
    g_timer.stop_calls = 0U;
    g_timer.reset_calls = 0U;
}

bool configure_carrier(void)
{
    return irremote_ra4m2_gpt_carrier_configure(7U, HIGH, 38000U, 50U);
}
}

extern const timer_instance_t g_test_timer = {
    &g_timer,
    NULL,
    &g_timer_api,
};

int main(void)
{
    reset_fake();
    irremote_ra4m2_gpt_carrier_send_begin();
    const bool normal = configure_carrier() &&
                        irremote_ra4m2_gpt_carrier_mark_start();
    irremote_ra4m2_gpt_carrier_mark_stop();
    const bool normal_end = irremote_ra4m2_gpt_carrier_send_end();

    reset_fake();
    irremote_ra4m2_gpt_carrier_send_begin();
    const bool retry_configured = configure_carrier();
    g_timer.start_failures = 1;
    const bool retry_mark = irremote_ra4m2_gpt_carrier_mark_start();
    irremote_ra4m2_gpt_carrier_mark_stop();
    const bool retry_end = irremote_ra4m2_gpt_carrier_send_end();
    const bool start_retried = (2U == g_timer.start_calls);

    reset_fake();
    irremote_ra4m2_gpt_carrier_send_begin();
    const bool failed_configured = configure_carrier();
    g_timer.start_failures = 2;
    const bool failed_mark = irremote_ra4m2_gpt_carrier_mark_start();
    const bool failed_end = irremote_ra4m2_gpt_carrier_send_end();

    reset_fake();
    irremote_ra4m2_gpt_carrier_send_begin();
    g_timer.period_failures = 1;
    const bool configure_failed = !configure_carrier();
    const bool configure_end_failed = !irremote_ra4m2_gpt_carrier_send_end();

    reset_fake();
    irremote_ra4m2_gpt_carrier_send_begin();
    const bool empty_configured = configure_carrier();
    const bool empty_end_failed = !irremote_ra4m2_gpt_carrier_send_end();

    printf("CARRIER_NORMAL\t%d\n", (normal && normal_end) ? 1 : 0);
    printf("CARRIER_START_RETRY\t%d\n",
           (retry_configured && retry_mark && retry_end && start_retried) ? 1 : 0);
    printf("CARRIER_START_FAILURE\t%d\n",
           (failed_configured && !failed_mark && !failed_end) ? 1 : 0);
    printf("CARRIER_CONFIG_FAILURE\t%d\n",
           (configure_failed && configure_end_failed) ? 1 : 0);
    printf("CARRIER_EMPTY_FAILURE\t%d\n",
           (empty_configured && empty_end_failed) ? 1 : 0);

    return (normal && normal_end &&
            retry_configured && retry_mark && retry_end && start_retried &&
            failed_configured && !failed_mark && !failed_end &&
            configure_failed && configure_end_failed &&
            empty_configured && empty_end_failed) ? 0 : 1;
}
