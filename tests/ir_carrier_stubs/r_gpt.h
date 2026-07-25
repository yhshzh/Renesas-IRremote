#ifndef TEST_IR_CARRIER_R_GPT_H_
#define TEST_IR_CARRIER_R_GPT_H_

#include <stdint.h>

typedef int32_t fsp_err_t;

enum
{
    FSP_SUCCESS = 0,
    FSP_ERR_INVALID_STATE = 30,
    FSP_ERR_ALREADY_OPEN = 14,
};

typedef int32_t gpt_io_pin_t;
#define GPT_IO_PIN_GTIOCA 0

struct timer_info_t
{
    uint32_t clock_frequency;
};

struct timer_api_t
{
    fsp_err_t (*open)(void *ctrl, const void *cfg);
    fsp_err_t (*stop)(void *ctrl);
    fsp_err_t (*reset)(void *ctrl);
    fsp_err_t (*infoGet)(void *ctrl, timer_info_t *info);
    fsp_err_t (*periodSet)(void *ctrl, uint32_t counts);
    fsp_err_t (*dutyCycleSet)(void *ctrl, uint32_t counts, gpt_io_pin_t pin);
    fsp_err_t (*start)(void *ctrl);
};

struct timer_instance_t
{
    void *p_ctrl;
    const void *p_cfg;
    const timer_api_t *p_api;
};

#endif
