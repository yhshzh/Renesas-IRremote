#ifndef TEST_AIRCON_IR_SERVICE_H_
#define TEST_AIRCON_IR_SERVICE_H_

#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct AirconStatus
{
    bool valid;
    bool learning;
    char protocol[24];
    bool power;
    char mode[12];
    float degrees;
    char fanspeed[16];
    char swingv[16];
    char swingh[16];
    bool quiet;
    bool turbo;
    bool econo;
    bool light;
    bool filter;
    bool clean;
    bool beep;
    bool ifeel;
    char frame_protocol[24];
    uint16_t frame_bits;
    uint16_t frame_rawlen;
    bool frame_overflow;
};

class AirconIrService
{
public:
    bool learning = false;
    int apply_count = 0;
    char last_apply_json[320] = {};

    void start_learning() { learning = true; }
    void stop_learning() { learning = false; }
    void clear_profile() {}

    bool apply_state_json(const char *json, char *error, size_t error_size)
    {
        apply_count++;
        snprintf(last_apply_json, sizeof(last_apply_json), "%s", (NULL == json) ? "" : json);
        if ((NULL != error) && (error_size > 0U)) { error[0] = '\0'; }
        return true;
    }

    bool restore_state_json(const char *, char *error, size_t error_size)
    {
        if ((NULL != error) && (error_size > 0U)) { error[0] = '\0'; }
        return true;
    }

    void state_json(char *out, size_t out_size, const char *) const
    {
        snprintf(out, out_size, "%s", "{\"kind\":\"state\",\"valid\":true}");
    }

    void profile_json(char *out, size_t out_size) const
    {
        snprintf(out, out_size, "%s", "{\"kind\":\"ac_profile\",\"valid\":true}");
    }

    void status(AirconStatus *out) const
    {
        memset(out, 0, sizeof(*out));
        out->valid = true;
        out->learning = learning;
        out->power = true;
        out->degrees = 24.0f;
        snprintf(out->protocol, sizeof(out->protocol), "%s", "NEC");
        snprintf(out->mode, sizeof(out->mode), "%s", "cool");
        snprintf(out->fanspeed, sizeof(out->fanspeed), "%s", "auto");
        snprintf(out->swingv, sizeof(out->swingv), "%s", "auto");
        snprintf(out->swingh, sizeof(out->swingh), "%s", "middle");
        snprintf(out->frame_protocol, sizeof(out->frame_protocol), "%s", "NEC");
    }
};

#endif
