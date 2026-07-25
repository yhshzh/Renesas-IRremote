#ifndef TEST_AIRCON_IR_SERVICE_H_
#define TEST_AIRCON_IR_SERVICE_H_

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app/app_json.h"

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
    AirconIrService()
    {
        memset(&state_, 0, sizeof(state_));
        state_.valid = true;
        state_.power = true;
        state_.degrees = 24.0f;
        snprintf(state_.protocol, sizeof(state_.protocol), "%s", "HAIER_AC");
        snprintf(state_.mode, sizeof(state_.mode), "%s", "cool");
        snprintf(state_.fanspeed, sizeof(state_.fanspeed), "%s", "auto");
        snprintf(state_.swingv, sizeof(state_.swingv), "%s", "auto");
        snprintf(state_.swingh, sizeof(state_.swingh), "%s", "middle");
        snprintf(state_.frame_protocol, sizeof(state_.frame_protocol), "%s", "HAIER_AC");
    }

    bool learning = false;
    int apply_count = 0;
    int ir_send_count = 0;
    char last_apply_json[320] = {};

    void start_learning() { learning = true; }
    void stop_learning() { learning = false; }
    void clear_profile() { state_.valid = false; }

    bool apply_state_json(const char *json, char *error, size_t error_size)
    {
        if (NULL == json)
        {
            set_error(error, error_size, "bad_state_json");
            return false;
        }

        AirconStatus next = state_;
        apply_fields(json, &next);
        next.valid = true;
        state_ = next;
        apply_count++;
        ir_send_count++;
        snprintf(last_apply_json, sizeof(last_apply_json), "%s", json);
        set_error(error, error_size, "");
        return true;
    }

    bool restore_state_json(const char *json, char *error, size_t error_size)
    {
        if (NULL == json)
        {
            set_error(error, error_size, "bad_state_json");
            return false;
        }
        apply_fields(json, &state_);
        state_.valid = true;
        set_error(error, error_size, "");
        return true;
    }

    void state_json(char *out, size_t out_size, const char *kind) const
    {
        snprintf(out,
                 out_size,
                 "{\"kind\":\"%s\",\"learning\":%s,\"ac\":{\"valid\":%s,"
                 "\"protocol\":\"%s\",\"power\":%s,\"mode\":\"%s\","
                 "\"degrees\":%.1f,\"fanspeed\":\"%s\",\"swingv\":\"%s\","
                 "\"swingh\":\"%s\",\"quiet\":%s,\"turbo\":%s,"
                 "\"econo\":%s,\"light\":%s,\"filter\":%s,\"clean\":%s,"
                 "\"beep\":%s,\"ifeel\":%s}}",
                 (NULL == kind) ? "state" : kind,
                 learning ? "true" : "false",
                 state_.valid ? "true" : "false",
                 state_.protocol,
                 state_.power ? "true" : "false",
                 state_.mode,
                 static_cast<double>(state_.degrees),
                 state_.fanspeed,
                 state_.swingv,
                 state_.swingh,
                 state_.quiet ? "true" : "false",
                 state_.turbo ? "true" : "false",
                 state_.econo ? "true" : "false",
                 state_.light ? "true" : "false",
                 state_.filter ? "true" : "false",
                 state_.clean ? "true" : "false",
                 state_.beep ? "true" : "false",
                 state_.ifeel ? "true" : "false");
    }

    void profile_json(char *out, size_t out_size) const
    {
        snprintf(out, out_size, "%s", "{\"kind\":\"ac_profile\",\"valid\":true}");
    }

    void status(AirconStatus *out) const
    {
        if (NULL == out) { return; }
        *out = state_;
        out->learning = learning;
    }

private:
    static void set_error(char *error, size_t error_size, const char *message)
    {
        if ((NULL != error) && (error_size > 0U))
        {
            snprintf(error, error_size, "%s", (NULL == message) ? "" : message);
        }
    }

    static void copy_text(char *out, size_t out_size, const char *value)
    {
        if ((NULL == out) || (0U == out_size)) { return; }
        strncpy(out, (NULL == value) ? "" : value, out_size - 1U);
        out[out_size - 1U] = '\0';
    }

    static void apply_fields(const char *json, AirconStatus *state)
    {
        bool bool_value = false;
        float float_value = 0.0f;
        char string_value[32] = {};
        if (app_json_get_bool(json, "power", &bool_value)) { state->power = bool_value; }
        if (app_json_get_string(json, "mode", string_value, sizeof(string_value)))
        {
            copy_text(state->mode, sizeof(state->mode), string_value);
        }
        if (app_json_get_float(json, "degrees", &float_value)) { state->degrees = float_value; }
        if (app_json_get_string(json, "fanspeed", string_value, sizeof(string_value)))
        {
            copy_text(state->fanspeed, sizeof(state->fanspeed), string_value);
        }
        if (app_json_get_string(json, "swingv", string_value, sizeof(string_value)))
        {
            copy_text(state->swingv, sizeof(state->swingv), string_value);
        }
        if (app_json_get_string(json, "swingh", string_value, sizeof(string_value)))
        {
            copy_text(state->swingh, sizeof(state->swingh), string_value);
        }
        if (app_json_get_bool(json, "quiet", &bool_value)) { state->quiet = bool_value; }
        if (app_json_get_bool(json, "turbo", &bool_value)) { state->turbo = bool_value; }
        if (app_json_get_bool(json, "econo", &bool_value)) { state->econo = bool_value; }
        if (app_json_get_bool(json, "light", &bool_value)) { state->light = bool_value; }
        if (app_json_get_bool(json, "filter", &bool_value)) { state->filter = bool_value; }
        if (app_json_get_bool(json, "clean", &bool_value)) { state->clean = bool_value; }
        if (app_json_get_bool(json, "beep", &bool_value)) { state->beep = bool_value; }
        if (app_json_get_bool(json, "ifeel", &bool_value)) { state->ifeel = bool_value; }
    }

    AirconStatus state_;
};

#endif
