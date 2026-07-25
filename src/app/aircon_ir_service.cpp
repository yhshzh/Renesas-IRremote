#include "app/aircon_ir_service.h"

#include <stdio.h>
#include <string.h>

#include "IRutils.h"
#include "app/app_json.h"
#include "ir_ra4m2/ir_ra4m2_gpt_carrier.h"
#include "ir_Coolix.h"

namespace
{
char g_command_raw_hex[(APP_GENERIC_IR_MAX_RAW_ENTRIES * 4U) + 1U];

const char *bool_text(bool value)
{
    return value ? "true" : "false";
}

int hex_digit(char value)
{
    if ((value >= '0') && (value <= '9'))
    {
        return value - '0';
    }
    if ((value >= 'a') && (value <= 'f'))
    {
        return value - 'a' + 10;
    }
    if ((value >= 'A') && (value <= 'F'))
    {
        return value - 'A' + 10;
    }
    return -1;
}

bool parse_u64_hex(const char *text, uint64_t *out)
{
    if ((NULL == text) || (NULL == out))
    {
        return false;
    }

    if (('0' == text[0]) && (('x' == text[1]) || ('X' == text[1])))
    {
        text += 2;
    }

    uint64_t value = 0ULL;
    bool any = false;
    while ('\0' != *text)
    {
        const int digit = hex_digit(*text++);
        if (digit < 0)
        {
            return false;
        }
        value = (value << 4U) | static_cast<uint64_t>(digit);
        any = true;
    }

    *out = value;
    return any;
}

void float1_text(float value, char *out, size_t out_size)
{
    int scaled = static_cast<int>((value * 10.0f) + ((value >= 0.0f) ? 0.5f : -0.5f));
    int whole = scaled / 10;
    int fraction = scaled % 10;

    if (fraction < 0)
    {
        fraction = -fraction;
    }

    snprintf(out, out_size, "%d.%d", whole, fraction);
}

void value_hex(uint64_t value, char *out, size_t out_size)
{
    const uint32_t upper = static_cast<uint32_t>(value >> 32U);
    const uint32_t lower = static_cast<uint32_t>(value & 0xFFFFFFFFULL);

    if (upper != 0U)
    {
        snprintf(out, out_size, "0x%lx%08lx", static_cast<unsigned long>(upper), static_cast<unsigned long>(lower));
    }
    else
    {
        snprintf(out, out_size, "0x%lx", static_cast<unsigned long>(lower));
    }
}

const char *mode_name(stdAc::opmode_t mode)
{
    switch (mode)
    {
        case stdAc::opmode_t::kOff:
            return "off";
        case stdAc::opmode_t::kAuto:
            return "auto";
        case stdAc::opmode_t::kCool:
            return "cool";
        case stdAc::opmode_t::kHeat:
            return "heat";
        case stdAc::opmode_t::kDry:
            return "dry";
        case stdAc::opmode_t::kFan:
            return "fan";
        default:
            return "auto";
    }
}

stdAc::opmode_t parse_mode(const char *value, stdAc::opmode_t current)
{
    if (0 == irremote_ra_strcasecmp(value, "off"))
    {
        return stdAc::opmode_t::kOff;
    }

    return IRac::strToOpmode(value, current);
}

const char *fan_name(stdAc::fanspeed_t fan)
{
    switch (fan)
    {
        case stdAc::fanspeed_t::kAuto:
            return "auto";
        case stdAc::fanspeed_t::kMin:
            return "min";
        case stdAc::fanspeed_t::kLow:
            return "low";
        case stdAc::fanspeed_t::kMedium:
            return "medium";
        case stdAc::fanspeed_t::kHigh:
            return "high";
        case stdAc::fanspeed_t::kMax:
            return "max";
        case stdAc::fanspeed_t::kMediumHigh:
            return "mediumHigh";
        default:
            return "auto";
    }
}

const char *swingv_name(stdAc::swingv_t swing)
{
    switch (swing)
    {
        case stdAc::swingv_t::kOff:
            return "off";
        case stdAc::swingv_t::kAuto:
            return "auto";
        case stdAc::swingv_t::kHighest:
            return "highest";
        case stdAc::swingv_t::kHigh:
            return "high";
        case stdAc::swingv_t::kMiddle:
            return "middle";
        case stdAc::swingv_t::kLow:
            return "low";
        case stdAc::swingv_t::kLowest:
            return "lowest";
        case stdAc::swingv_t::kUpperMiddle:
            return "upperMiddle";
        default:
            return "off";
    }
}

const char *swingh_name(stdAc::swingh_t swing)
{
    switch (swing)
    {
        case stdAc::swingh_t::kOff:
            return "off";
        case stdAc::swingh_t::kAuto:
            return "auto";
        case stdAc::swingh_t::kLeftMax:
            return "leftMax";
        case stdAc::swingh_t::kLeft:
            return "left";
        case stdAc::swingh_t::kMiddle:
            return "middle";
        case stdAc::swingh_t::kRight:
            return "right";
        case stdAc::swingh_t::kRightMax:
            return "rightMax";
        case stdAc::swingh_t::kWide:
            return "wide";
        default:
            return "off";
    }
}

bool is_coolix_family(decode_type_t protocol)
{
    return (COOLIX == protocol) || (COOLIX48 == protocol);
}
}

AirconIrService::AirconIrService() :
    receiver_(APP_IR_RX_PIN, APP_IR_RECV_BUFFER_SIZE, APP_IR_RECV_TIMEOUT_MS),
    ac_sender_(APP_IR_TX_PIN),
    generic_sender_(APP_IR_TX_PIN),
    results_(),
    current_state_(),
    previous_state_(),
    last_frame_(),
    learning_mode_(IrLearningMode::None),
    receiver_enabled_(false),
    current_state_valid_(false),
    previous_state_valid_(false),
    command_capture_ready_(false),
    command_capture_valid_(false),
    command_protocol_(UNKNOWN),
    command_value_(0ULL),
    command_bits_(0U),
    command_raw_length_(0U),
    command_raw_()
{
    last_frame_.decode_type = UNKNOWN;
    last_frame_.value = 0ULL;
    last_frame_.bits = 0U;
    last_frame_.rawlen = 0U;
    last_frame_.overflow = false;
}

void AirconIrService::begin()
{
    IRac::initState(&current_state_);
    IRac::initState(&previous_state_);
    generic_sender_.begin();
}

void AirconIrService::start_learning()
{
    if (!receiver_enabled_)
    {
        receiver_.enableIRIn(true);
        receiver_enabled_ = true;
    }
    else
    {
        receiver_.resume();
    }

    learning_mode_ = IrLearningMode::Aircon;
    clear_command_capture();
}

void AirconIrService::start_command_learning()
{
    if (!receiver_enabled_)
    {
        receiver_.enableIRIn(true);
        receiver_enabled_ = true;
    }
    else
    {
        receiver_.resume();
    }

    clear_command_capture();
    learning_mode_ = IrLearningMode::GenericCommand;
}

void AirconIrService::stop_learning()
{
    learning_mode_ = IrLearningMode::None;
    if (receiver_enabled_)
    {
        receiver_.disableIRIn();
        receiver_enabled_ = false;
    }
}

bool AirconIrService::is_learning() const
{
    return IrLearningMode::None != learning_mode_;
}

IrLearningMode AirconIrService::learning_mode() const
{
    return learning_mode_;
}

bool AirconIrService::command_capture_ready() const
{
    return command_capture_ready_;
}

bool AirconIrService::command_capture_valid() const
{
    return command_capture_valid_;
}

void AirconIrService::clear_command_capture()
{
    command_capture_ready_ = false;
    command_capture_valid_ = false;
    command_protocol_ = UNKNOWN;
    command_value_ = 0ULL;
    command_bits_ = 0U;
    command_raw_length_ = 0U;
}

void AirconIrService::clear_profile()
{
    IRac::initState(&current_state_);
    IRac::initState(&previous_state_);
    current_state_valid_ = false;
    previous_state_valid_ = false;
    last_frame_.decode_type = UNKNOWN;
    last_frame_.value = 0ULL;
    last_frame_.bits = 0U;
    last_frame_.rawlen = 0U;
    last_frame_.overflow = false;
}

bool AirconIrService::poll()
{
    if (IrLearningMode::None == learning_mode_)
    {
        return false;
    }

    if (!receiver_.decode(&results_))
    {
        return false;
    }

    last_frame_.decode_type = results_.decode_type;
    last_frame_.value = results_.value;
    last_frame_.bits = results_.bits;
    last_frame_.rawlen = results_.rawlen;
    last_frame_.overflow = results_.overflow;

    const IrLearningMode completed_mode = learning_mode_;
    if (IrLearningMode::GenericCommand == completed_mode)
    {
        command_capture_ready_ = true;
        command_protocol_ = results_.decode_type;
        command_value_ = results_.value;
        command_bits_ = results_.bits;
        const bool protocol_valid = (UNKNOWN != command_protocol_) &&
                                    (command_bits_ > 0U) &&
                                    (command_bits_ <= 64U);

        const uint16_t available = (results_.rawlen > kStartOffset) ?
                                   static_cast<uint16_t>(results_.rawlen - kStartOffset) : 0U;
        if (!results_.overflow && (available > 0U) && (available <= APP_GENERIC_IR_MAX_RAW_ENTRIES))
        {
            command_raw_length_ = available;
            for (uint16_t i = 0U; i < available; i++)
            {
                const uint32_t usecs = static_cast<uint32_t>(results_.rawbuf[i + kStartOffset]) * kRawTick;
                command_raw_[i] = static_cast<uint16_t>((usecs > 0xFFFFU) ? 0xFFFFU : usecs);
            }
        }
        command_capture_valid_ = protocol_valid || (command_raw_length_ > 0U);
        if (!command_capture_valid_)
        {
            clear_command_capture();
            receiver_.resume();
            return false;
        }
    }
    else
    {
        stdAc::state_t decoded_state;
        if (!decode_ac_state(results_, &decoded_state))
        {
            receiver_.resume();
            return false;
        }

        current_state_ = decoded_state;
        previous_state_ = decoded_state;
        current_state_valid_ = true;
        previous_state_valid_ = true;
    }

    stop_learning();
    return true;
}

bool AirconIrService::command_profile_json(const char *key,
                                           uint8_t logical_slot,
                                           uint32_t generation,
                                           char *out,
                                           size_t out_size,
                                           char *error,
                                           size_t error_size) const
{
    if ((NULL == key) || ('\0' == key[0]) || (NULL == out) || (0U == out_size))
    {
        set_error(error, error_size, "bad_command_capture");
        return false;
    }
    out[0] = '\0';

    if (!command_capture_ready_ || !command_capture_valid_)
    {
        set_error(error, error_size, command_capture_ready_ ? "unsupported_command" : "no_command_capture");
        return false;
    }

    char value[24];
    value_hex(command_value_, value, sizeof(value));
    const String protocol = typeToString(command_protocol_);
    int written = snprintf(out,
                           out_size,
                           "{\"kind\":\"ir_command\",\"version\":1,\"valid\":true,"
                           "\"slot\":%u,\"generation\":%lu,"
                           "\"key\":\"%s\",\"protocol\":\"%s\",\"bits\":%u,"
                           "\"value\":\"%s\",\"hz\":%u,\"raw\":\"",
                           static_cast<unsigned int>(logical_slot),
                           static_cast<unsigned long>(generation),
                           key,
                           protocol.c_str(),
                           static_cast<unsigned int>(command_bits_),
                           value,
                           static_cast<unsigned int>(APP_GENERIC_IR_CARRIER_HZ));
    if ((written < 0) || (static_cast<size_t>(written) >= out_size))
    {
        out[0] = '\0';
        set_error(error, error_size, "command_too_long");
        return false;
    }

    size_t offset = static_cast<size_t>(written);
    for (uint16_t i = 0U; i < command_raw_length_; i++)
    {
        if ((offset + 4U + 3U) >= out_size)
        {
            out[0] = '\0';
            set_error(error, error_size, "command_too_long");
            return false;
        }
        written = snprintf(out + offset, out_size - offset, "%04X", command_raw_[i]);
        if (4 != written)
        {
            out[0] = '\0';
            set_error(error, error_size, "command_encode_failed");
            return false;
        }
        offset += 4U;
    }

    snprintf(out + offset, out_size - offset, "\"}\n");
    set_error(error, error_size, "");
    return true;
}

bool AirconIrService::send_command_json(const char *json, char *error, size_t error_size)
{
    if (NULL == json)
    {
        set_error(error, error_size, "bad_command_json");
        return false;
    }

    bool valid = false;
    if (!app_json_get_bool(json, "valid", &valid) || !valid)
    {
        set_error(error, error_size, "command_not_learned");
        return false;
    }

    char protocol_text[40] = {};
    char value_text[24] = {};
    int32_t bits = 0;
    int32_t hz = static_cast<int32_t>(APP_GENERIC_IR_CARRIER_HZ);
    const bool has_protocol = app_json_get_string(json, "protocol", protocol_text, sizeof(protocol_text));
    const bool has_value = app_json_get_string(json, "value", value_text, sizeof(value_text));
    (void) app_json_get_int(json, "bits", &bits);
    (void) app_json_get_int(json, "hz", &hz);

    bool sent = false;
    bool protocol_supported = false;
    uint64_t value = 0ULL;
    if (has_protocol && has_value && (bits > 0) && (bits <= 64) && parse_u64_hex(value_text, &value))
    {
        const decode_type_t protocol = strToDecodeType(protocol_text);
        if (UNKNOWN != protocol)
        {
            for (uint8_t attempt = 0U; attempt < 2U; attempt++)
            {
                irremote_ra4m2_gpt_carrier_send_begin();
                const bool accepted = generic_sender_.send(protocol,
                                                           value,
                                                           static_cast<uint16_t>(bits),
                                                           0U);
                const bool waveform_ok = irremote_ra4m2_gpt_carrier_send_end();
                if (!accepted)
                {
                    break;
                }
                protocol_supported = true;
                if (waveform_ok)
                {
                    sent = true;
                    break;
                }
            }
        }
    }

    if (!sent && !protocol_supported)
    {
        g_command_raw_hex[0] = '\0';
        if (!app_json_get_string(json, "raw", g_command_raw_hex, sizeof(g_command_raw_hex)))
        {
            set_error(error, error_size, "no_raw_command");
            return false;
        }

        const size_t raw_chars = strlen(g_command_raw_hex);
        if ((0U == raw_chars) || (0U != (raw_chars % 4U)))
        {
            set_error(error, error_size, "bad_raw_command");
            return false;
        }

        const size_t raw_length = raw_chars / 4U;
        if (raw_length > APP_GENERIC_IR_MAX_RAW_ENTRIES)
        {
            set_error(error, error_size, "raw_command_too_long");
            return false;
        }

        for (size_t i = 0U; i < raw_length; i++)
        {
            uint16_t entry = 0U;
            for (size_t digit_index = 0U; digit_index < 4U; digit_index++)
            {
                const int digit = hex_digit(g_command_raw_hex[(i * 4U) + digit_index]);
                if (digit < 0)
                {
                    set_error(error, error_size, "bad_raw_command");
                    return false;
                }
                entry = static_cast<uint16_t>((entry << 4U) | static_cast<uint16_t>(digit));
            }
            command_raw_[i] = entry;
        }

        const uint16_t carrier = static_cast<uint16_t>((hz > 0) && (hz <= 65000) ? hz : APP_GENERIC_IR_CARRIER_HZ);
        for (uint8_t attempt = 0U; attempt < 2U; attempt++)
        {
            irremote_ra4m2_gpt_carrier_send_begin();
            generic_sender_.sendRaw(command_raw_, static_cast<uint16_t>(raw_length), carrier);
            if (irremote_ra4m2_gpt_carrier_send_end())
            {
                sent = true;
                break;
            }
        }
    }

    set_error(error, error_size, sent ? "" : "send_failed");
    return sent;
}

bool AirconIrService::apply_state_json(const char *json, char *error, size_t error_size)
{
    stdAc::state_t next_state = current_state_;
    if (!parse_state_json(json, &next_state, error, error_size))
    {
        return false;
    }

    const stdAc::state_t rollback_state = current_state_;
    const bool rollback_state_valid = current_state_valid_;

    current_state_ = next_state;
    current_state_valid_ = true;
    if (!send_current_state(error, error_size))
    {
        current_state_ = rollback_state;
        current_state_valid_ = rollback_state_valid;
        return false;
    }

    return true;
}

bool AirconIrService::restore_state_json(const char *json, char *error, size_t error_size)
{
    stdAc::state_t restored_state = current_state_;
    if (!parse_state_json(json, &restored_state, error, error_size))
    {
        return false;
    }

    current_state_ = restored_state;
    previous_state_ = restored_state;
    current_state_valid_ = true;
    previous_state_valid_ = true;
    set_error(error, error_size, "");
    return true;
}

void AirconIrService::profile_json(char *out, size_t out_size) const
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    char degrees[16];
    char sensor[16];
    float1_text(current_state_.degrees, degrees, sizeof(degrees));
    float1_text(current_state_.sensorTemperature, sensor, sizeof(sensor));

    const String ac_protocol = typeToString(current_state_.protocol);
    snprintf(out,
             out_size,
             "{\"kind\":\"ac_profile\",\"version\":1,\"valid\":%s,"
             "\"protocol\":\"%s\",\"model\":%d,\"power\":%s,"
             "\"mode\":\"%s\",\"degrees\":%s,\"celsius\":%s,"
             "\"fanspeed\":\"%s\",\"swingv\":\"%s\",\"swingh\":\"%s\","
             "\"quiet\":%s,\"turbo\":%s,\"econo\":%s,\"light\":%s,"
             "\"filter\":%s,\"clean\":%s,\"beep\":%s,\"sleep\":%d,"
             "\"clock\":%d,\"command\":%d,\"ifeel\":%s,"
             "\"sensor_temperature\":%s}\n",
             bool_text(current_state_valid_),
             ac_protocol.c_str(),
             static_cast<int>(current_state_.model),
             bool_text(current_state_.power),
             mode_name(current_state_.mode),
             degrees,
             bool_text(current_state_.celsius),
             fan_name(current_state_.fanspeed),
             swingv_name(current_state_.swingv),
             swingh_name(current_state_.swingh),
             bool_text(current_state_.quiet),
             bool_text(current_state_.turbo),
             bool_text(current_state_.econo),
             bool_text(current_state_.light),
             bool_text(current_state_.filter),
             bool_text(current_state_.clean),
             bool_text(current_state_.beep),
             static_cast<int>(current_state_.sleep),
             static_cast<int>(current_state_.clock),
             static_cast<int>(current_state_.command),
             bool_text(current_state_.iFeel),
             sensor);
}

void AirconIrService::state_json(char *out, size_t out_size, const char *kind) const
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    char degrees[16];
    char sensor[16];
    char value[24];
    float1_text(current_state_.degrees, degrees, sizeof(degrees));
    float1_text(current_state_.sensorTemperature, sensor, sizeof(sensor));
    value_hex(last_frame_.value, value, sizeof(value));

    const String frame_protocol = typeToString(last_frame_.decode_type);
    const String ac_protocol = typeToString(current_state_.protocol);
    snprintf(out,
             out_size,
             "{\"kind\":\"%s\",\"learning\":%s,"
             "\"frame\":{\"protocol\":\"%s\",\"bits\":%u,\"value_hex\":\"%s\","
             "\"rawlen\":%u,\"overflow\":%s},"
             "\"ac\":{\"valid\":%s,\"protocol\":\"%s\",\"model\":%d,"
             "\"power\":%s,\"mode\":\"%s\",\"degrees\":%s,\"celsius\":%s,"
             "\"fanspeed\":\"%s\",\"swingv\":\"%s\",\"swingh\":\"%s\","
             "\"quiet\":%s,\"turbo\":%s,\"econo\":%s,\"light\":%s,"
             "\"filter\":%s,\"clean\":%s,\"beep\":%s,\"sleep\":%d,"
             "\"clock\":%d,\"command\":%d,\"ifeel\":%s,"
             "\"sensor_temperature\":%s}}\n",
             (NULL == kind) ? "state" : kind,
             bool_text(IrLearningMode::Aircon == learning_mode_),
             frame_protocol.c_str(),
             static_cast<unsigned int>(last_frame_.bits),
             value,
             static_cast<unsigned int>(last_frame_.rawlen),
             bool_text(last_frame_.overflow),
             bool_text(current_state_valid_),
             ac_protocol.c_str(),
             static_cast<int>(current_state_.model),
             bool_text(current_state_.power),
             mode_name(current_state_.mode),
             degrees,
             bool_text(current_state_.celsius),
             fan_name(current_state_.fanspeed),
             swingv_name(current_state_.swingv),
             swingh_name(current_state_.swingh),
             bool_text(current_state_.quiet),
             bool_text(current_state_.turbo),
             bool_text(current_state_.econo),
             bool_text(current_state_.light),
             bool_text(current_state_.filter),
             bool_text(current_state_.clean),
             bool_text(current_state_.beep),
             static_cast<int>(current_state_.sleep),
             static_cast<int>(current_state_.clock),
             static_cast<int>(current_state_.command),
             bool_text(current_state_.iFeel),
             sensor);
}

void AirconIrService::status(AirconStatus *out) const
{
    if (NULL == out)
    {
        return;
    }

    memset(out, 0, sizeof(*out));
    out->valid = current_state_valid_;
    out->learning = (IrLearningMode::Aircon == learning_mode_);
    snprintf(out->protocol, sizeof(out->protocol), "%s", typeToString(current_state_.protocol).c_str());
    out->power = current_state_.power;
    snprintf(out->mode, sizeof(out->mode), "%s", mode_name(current_state_.mode));
    out->degrees = current_state_.degrees;
    snprintf(out->fanspeed, sizeof(out->fanspeed), "%s", fan_name(current_state_.fanspeed));
    snprintf(out->swingv, sizeof(out->swingv), "%s", swingv_name(current_state_.swingv));
    snprintf(out->swingh, sizeof(out->swingh), "%s", swingh_name(current_state_.swingh));
    out->quiet = current_state_.quiet;
    out->turbo = current_state_.turbo;
    out->econo = current_state_.econo;
    out->light = current_state_.light;
    out->filter = current_state_.filter;
    out->clean = current_state_.clean;
    out->beep = current_state_.beep;
    out->ifeel = current_state_.iFeel;
    snprintf(out->frame_protocol, sizeof(out->frame_protocol), "%s", typeToString(last_frame_.decode_type).c_str());
    out->frame_bits = last_frame_.bits;
    out->frame_rawlen = last_frame_.rawlen;
    out->frame_overflow = last_frame_.overflow;
}

bool AirconIrService::parse_state_json(const char *json,
                                       stdAc::state_t *state,
                                       char *error,
                                       size_t error_size) const
{
    if ((NULL == json) || (NULL == state))
    {
        set_error(error, error_size, "bad_state_json");
        return false;
    }

    if (!current_state_valid_)
    {
        IRac::initState(state);
    }

    char protocol[40];
    if (app_json_get_string(json, "protocol", protocol, sizeof(protocol)))
    {
        state->protocol = strToDecodeType(protocol);
    }

    if (UNKNOWN == state->protocol)
    {
        set_error(error, error_size, "no_protocol");
        return false;
    }

    if (!IRac::isProtocolSupported(state->protocol))
    {
        set_error(error, error_size, "unsupported_protocol");
        return false;
    }

    update_field_strings(json, state);
    update_field_numbers(json, state);
    update_field_bools(json, state);
    set_error(error, error_size, "");
    return true;
}

bool AirconIrService::decode_ac_state(const decode_results &results, stdAc::state_t *state)
{
    if (NULL == state)
    {
        return false;
    }

    const stdAc::state_t *previous = NULL;
    if (previous_state_valid_)
    {
        if ((previous_state_.protocol == results.decode_type) ||
            (is_coolix_family(previous_state_.protocol) && is_coolix_family(results.decode_type)))
        {
            previous = &previous_state_;
        }
    }

    if (IRAcUtils::decodeToState(&results, state, previous))
    {
        return true;
    }

#if DECODE_COOLIX48
    if (COOLIX48 == results.decode_type)
    {
        IRCoolixAC ac(kGpioUnused);
        ac.setRawFromCoolix48(results.value);
        *state = ac.toCommon(previous);
        state->protocol = COOLIX48;
        return true;
    }
#endif

    return false;
}

bool AirconIrService::send_current_state(char *error, size_t error_size)
{
    const stdAc::state_t *previous = previous_state_valid_ ? &previous_state_ : NULL;
    bool accepted = false;
    bool sent = false;
    for (uint8_t attempt = 0U; attempt < 2U; attempt++)
    {
        irremote_ra4m2_gpt_carrier_send_begin();
        accepted = ac_sender_.sendAc(current_state_, previous);
        const bool waveform_ok = irremote_ra4m2_gpt_carrier_send_end();
        if (!accepted)
        {
            break;
        }
        if (waveform_ok)
        {
            sent = true;
            break;
        }
    }
    if (!accepted || !sent)
    {
        set_error(error, error_size, "send_failed");
        return false;
    }

    previous_state_ = current_state_;
    previous_state_valid_ = true;
    set_error(error, error_size, "");
    return true;
}

void AirconIrService::set_error(char *error, size_t error_size, const char *message) const
{
    if ((NULL == error) || (0U == error_size))
    {
        return;
    }

    snprintf(error, error_size, "%s", (NULL == message) ? "" : message);
}

void AirconIrService::update_field_strings(const char *json, stdAc::state_t *state) const
{
    char value[32];
    if (app_json_get_string(json, "mode", value, sizeof(value)))
    {
        state->mode = parse_mode(value, state->mode);
    }

    if (app_json_get_string(json, "fanspeed", value, sizeof(value)))
    {
        state->fanspeed = IRac::strToFanspeed(value, state->fanspeed);
    }

    if (app_json_get_string(json, "swingv", value, sizeof(value)))
    {
        state->swingv = IRac::strToSwingV(value, state->swingv);
    }

    if (app_json_get_string(json, "swingh", value, sizeof(value)))
    {
        state->swingh = IRac::strToSwingH(value, state->swingh);
    }
}

void AirconIrService::update_field_numbers(const char *json, stdAc::state_t *state) const
{
    int32_t int_value = 0;
    float float_value = 0.0f;

    if (app_json_get_int(json, "model", &int_value))
    {
        state->model = static_cast<int16_t>(int_value);
    }

    if (app_json_get_float(json, "degrees", &float_value))
    {
        state->degrees = float_value;
    }

    if (app_json_get_int(json, "sleep", &int_value))
    {
        state->sleep = static_cast<int16_t>(int_value);
    }

    if (app_json_get_int(json, "clock", &int_value))
    {
        state->clock = static_cast<int16_t>(int_value);
    }

    if (app_json_get_int(json, "command", &int_value))
    {
        if ((int_value >= static_cast<int32_t>(stdAc::ac_command_t::kControlCommand)) &&
            (int_value <= static_cast<int32_t>(stdAc::ac_command_t::kLastAcCommandEnum)))
        {
            state->command = static_cast<stdAc::ac_command_t>(int_value);
        }
    }

    if (app_json_get_float(json, "sensor_temperature", &float_value))
    {
        state->sensorTemperature = float_value;
    }
}

void AirconIrService::update_field_bools(const char *json, stdAc::state_t *state) const
{
    bool bool_value = false;

    if (app_json_get_bool(json, "power", &bool_value))
    {
        state->power = bool_value;
    }

    if (app_json_get_bool(json, "celsius", &bool_value))
    {
        state->celsius = bool_value;
    }

    if (app_json_get_bool(json, "quiet", &bool_value))
    {
        state->quiet = bool_value;
    }

    if (app_json_get_bool(json, "turbo", &bool_value))
    {
        state->turbo = bool_value;
    }

    if (app_json_get_bool(json, "econo", &bool_value))
    {
        state->econo = bool_value;
    }

    if (app_json_get_bool(json, "light", &bool_value))
    {
        state->light = bool_value;
    }

    if (app_json_get_bool(json, "filter", &bool_value))
    {
        state->filter = bool_value;
    }

    if (app_json_get_bool(json, "clean", &bool_value))
    {
        state->clean = bool_value;
    }

    if (app_json_get_bool(json, "beep", &bool_value))
    {
        state->beep = bool_value;
    }

    if (app_json_get_bool(json, "ifeel", &bool_value))
    {
        state->iFeel = bool_value;
    }
}
