#include "app/remote_controller.h"

#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "app/app_identity.h"
#include "app/app_json.h"

#undef APP_MQTT_CLIENT_ID
#undef APP_MQTT_BASE_TOPIC
#define APP_MQTT_CLIENT_ID (app_identity_get()->mqtt_client_id)
#define APP_MQTT_BASE_TOPIC (app_identity_get()->mqtt_base_topic)

#define APP_STRINGIFY_HELPER(value) #value
#define APP_STRINGIFY(value) APP_STRINGIFY_HELPER(value)

#ifndef IRREMOTE_RA4M2_USE_IRQ_RECV
#define IRREMOTE_RA4M2_USE_IRQ_RECV 0
#endif

#ifndef IRREMOTE_RA4M2_USE_SYSTICK_RECV
#define IRREMOTE_RA4M2_USE_SYSTICK_RECV 0
#endif

#ifndef IRREMOTE_RA4M2_USE_GPT_SEND
#define IRREMOTE_RA4M2_USE_GPT_SEND 0
#endif

#if IRREMOTE_RA4M2_USE_IRQ_RECV
#define APP_IR_RECV_BACKEND "external_irq"
#elif IRREMOTE_RA4M2_USE_SYSTICK_RECV
#define APP_IR_RECV_BACKEND "systick"
#else
#define APP_IR_RECV_BACKEND "polling"
#endif

#if IRREMOTE_RA4M2_USE_GPT_SEND
#define APP_IR_SEND_BACKEND "gpt_pwm"
#else
#define APP_IR_SEND_BACKEND "gpio_software"
#endif

namespace
{
char g_profile_buffer[APP_PROFILE_FLASH_MAX_JSON + 1U];

void trim_line(char *value)
{
    if (NULL == value)
    {
        return;
    }

    size_t len = strlen(value);
    while ((len > 0U) && (('\n' == value[len - 1U]) || ('\r' == value[len - 1U]) || (' ' == value[len - 1U])))
    {
        value[len - 1U] = '\0';
        len--;
    }
}

const char *next_text(const char *current, const char *const *values, size_t count)
{
    if ((NULL == current) || (NULL == values) || (0U == count))
    {
        return "";
    }

    for (size_t i = 0U; i < count; i++)
    {
        if (0 == strcmp(current, values[i]))
        {
            return values[(i + 1U) % count];
        }
    }

    return values[0];
}

int rounded_degrees(float value)
{
    return static_cast<int>(value + ((value >= 0.0f) ? 0.5f : -0.5f));
}

int clamp_degrees(int value)
{
    if (value < 16)
    {
        return 16;
    }
    if (value > 30)
    {
        return 30;
    }
    return value;
}

const char *on_off_cn(bool value)
{
    return value ? "开" : "关";
}

const char *mode_cn(const char *mode)
{
    if (0 == strcmp(mode, "cool"))
    {
        return "制冷";
    }
    if (0 == strcmp(mode, "heat"))
    {
        return "制热";
    }
    if (0 == strcmp(mode, "dry"))
    {
        return "除湿";
    }
    if (0 == strcmp(mode, "fan"))
    {
        return "送风";
    }
    if (0 == strcmp(mode, "auto"))
    {
        return "自动";
    }
    return "关";
}
}

RemoteController::RemoteController() :
    transport_(),
    ir_(),
    ha_(),
    profile_store_(),
    ui_(),
    active_slot_(0U),
    slot_valid_(),
    slot_protocols_(),
    last_ha_active_slot_(0xFFU),
    last_wifi_status_version_(0U),
    last_wifi_credentials_version_(0U),
    last_mqtt_status_version_(0U),
    last_ha_learning_(false),
    ha_slot_state_dirty_(true)
{
}

void RemoteController::transport_idle_callback(void *context)
{
    if (NULL == context)
    {
        return;
    }

    static_cast<RemoteController *>(context)->service_ui_during_transport_wait();
}

void RemoteController::service_ui_during_transport_wait()
{
    update_local_ui_context();
    (void) ui_.poll(ir_, transport_);
}

void RemoteController::begin()
{
    ir_.begin();
    profile_store_.begin();
    refresh_profile_slot_summaries();
    active_slot_ = 0U;
    (void) load_profile_from_slot(active_slot_, false);

    update_local_ui_context();
    ui_.begin();
    transport_.set_idle_callback(&RemoteController::transport_idle_callback, this);
    transport_.begin();
    ha_.begin(transport_);
    last_wifi_status_version_ = transport_.wifi_status_version();
    last_wifi_credentials_version_ = transport_.wifi_credentials_version();
    last_mqtt_status_version_ = transport_.mqtt_status_version();
}

void RemoteController::poll()
{
    TransportPacket packet;
    while (transport_.poll(&packet))
    {
        bool profile_changed = false;
        if (handle_ha_slot_packet(packet))
        {
            ha_slot_state_dirty_ = true;
        }
        else if (!ha_.handle_packet(packet, transport_, ir_, &profile_changed))
        {
            handle_packet(packet);
        }
        else if (profile_changed)
        {
            save_profile_to_flash();
        }
    }

    if (ir_.poll())
    {
        char payload[900];
        make_state_json(payload, sizeof(payload), "ir_rx");
        transport_.broadcast(payload);
        save_profile_to_flash();
        ha_.publish_profile(transport_, ir_);
        ha_.publish_state(transport_, ir_);
        ha_slot_state_dirty_ = true;
    }

    const uint32_t wifi_status_version = transport_.wifi_status_version();
    if (wifi_status_version != last_wifi_status_version_)
    {
        last_wifi_status_version_ = wifi_status_version;
        broadcast_state("state");
    }

    const uint32_t wifi_credentials_version = transport_.wifi_credentials_version();
    if (wifi_credentials_version != last_wifi_credentials_version_)
    {
        last_wifi_credentials_version_ = wifi_credentials_version;
        save_wifi_config_from_transport();
    }

    const uint32_t mqtt_status_version = transport_.mqtt_status_version();
    if (mqtt_status_version != last_mqtt_status_version_)
    {
        last_mqtt_status_version_ = mqtt_status_version;
        broadcast_state("state");
        ha_slot_state_dirty_ = true;
    }

    ha_.poll(transport_, ir_);
    publish_ha_slot_state_if_needed(false);

    update_local_ui_context();
    const LocalUiAction action = ui_.poll(ir_, transport_);
    if (LocalUiAction::None != action)
    {
        handle_local_action(action);
    }
}

void RemoteController::handle_packet(const TransportPacket &packet)
{
    char kind[32];
    if (!app_json_get_string(packet.payload, "kind", kind, sizeof(kind)))
    {
        send_error(packet.link, "missing_kind");
        return;
    }

    if ((0 == strcmp(kind, "hello")) || (0 == strcmp(kind, "get_state")))
    {
        char payload[900];
        make_state_json(payload, sizeof(payload), "state");
        transport_.send(packet.link, payload);
    }
    else if (0 == strcmp(kind, "diag"))
    {
        char payload[1300];
        make_diag_json(payload, sizeof(payload));
        transport_.send(packet.link, payload);
    }
    else if (0 == strcmp(kind, "learn_start"))
    {
        ir_.start_learning();
        send_ack(packet.link, "learn_started");
        ha_.publish_state(transport_, ir_);
    }
    else if (0 == strcmp(kind, "learn_stop"))
    {
        ir_.stop_learning();
        send_ack(packet.link, "learn_stopped");
        ha_.publish_state(transport_, ir_);
    }
    else if (0 == strcmp(kind, "ac_set"))
    {
        char error[48];
        if (!ir_.apply_state_json(packet.payload, error, sizeof(error)))
        {
            send_error(packet.link, error);
            return;
        }

        char payload[900];
        make_state_json(payload, sizeof(payload), "ir_tx");
        transport_.send(packet.link, payload);
        save_profile_to_flash();
        ha_.publish_profile(transport_, ir_);
        ha_.publish_state(transport_, ir_);
    }
    else if (0 == strcmp(kind, "wifi_set"))
    {
        char ssid[80];
        char password[80];
        if (!app_json_get_string(packet.payload, "ssid", ssid, sizeof(ssid)) ||
            !app_json_get_string(packet.payload, "password", password, sizeof(password)))
        {
            send_error(packet.link, "missing_wifi_credentials");
            return;
        }

        send_ack(packet.link, "wifi_connecting");
        transport_.configure_wifi(ssid, password);
    }
    else if (0 == strcmp(kind, "wifi_reset"))
    {
        send_ack(packet.link, "wifi_resetting");
        if (!connect_configured_wifi())
        {
            transport_.reset_wifi();
        }
        last_wifi_status_version_ = transport_.wifi_status_version();
        broadcast_state("state");
    }
    else if (0 == strcmp(kind, "ble_reset"))
    {
        send_ack(packet.link, "ble_resetting");
        transport_.reset_ble();
        broadcast_state("state");
    }
    else
    {
        send_error(packet.link, "unknown_kind");
    }
}

bool RemoteController::handle_ha_slot_packet(const TransportPacket &packet)
{
    if (TransportKind::Mqtt != packet.link.kind)
    {
        return false;
    }

    if (matches_ha_topic(packet.topic, "profile/active_slot/set"))
    {
        uint8_t slot = 0U;
        if (!parse_slot_number(packet.payload, &slot))
        {
            ha_.publish_ack(transport_, "bad_slot");
            return true;
        }

        select_profile_slot(slot);
        ha_.publish_ack(transport_, "slot_selected");
        ha_.publish_slot_state(transport_,
                               active_slot_,
                               APP_PROFILE_SLOT_COUNT,
                               ir_.is_learning(),
                               slot_valid_,
                               slot_protocols_);
        return true;
    }

    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        char suffix[48];
        snprintf(suffix,
                 sizeof(suffix),
                 "profile/slot/%u/learn/set",
                 static_cast<unsigned int>(slot + 1U));
        if (matches_ha_topic(packet.topic, suffix))
        {
            start_learning_on_slot(slot);
            return true;
        }
    }

    return false;
}

void RemoteController::handle_local_action(LocalUiAction action)
{
    switch (action)
    {
        case LocalUiAction::PowerToggle:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            char command[128];
            char notice[24];
            const bool next_power = !status.power;
            if (next_power)
            {
                const char *mode = (0 == strcmp(status.mode, "off")) ? "cool" : status.mode;
                snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"%s\"}", mode);
            }
            else
            {
                snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":false,\"mode\":\"off\"}");
            }
            snprintf(notice, sizeof(notice), "电源 %s", on_off_cn(next_power));
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::TempUp:
        case LocalUiAction::TempDown:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            const int delta = (LocalUiAction::TempUp == action) ? 1 : -1;
            const int next_temp = clamp_degrees(rounded_degrees(status.degrees) + delta);
            const char *mode = (0 == strcmp(status.mode, "off")) ? "cool" : status.mode;
            char command[160];
            char notice[24];
            snprintf(command,
                     sizeof(command),
                     "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"%s\",\"degrees\":%d.0}",
                     mode,
                     next_temp);
            snprintf(notice, sizeof(notice), "温度 %dC", next_temp);
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::ModeNext:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            static const char *const modes[] = {"cool", "heat", "dry", "fan", "auto"};
            const char *next_mode = (0 == strcmp(status.mode, "off")) ?
                                    modes[0] :
                                    next_text(status.mode, modes, sizeof(modes) / sizeof(modes[0]));
            char command[128];
            char notice[24];
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"%s\"}", next_mode);
            snprintf(notice, sizeof(notice), "模式 %s", mode_cn(next_mode));
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::FanNext:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            static const char *const fans[] = {"auto", "min", "low", "medium", "high", "max", "mediumHigh"};
            const char *next_fan = next_text(status.fanspeed, fans, sizeof(fans) / sizeof(fans[0]));
            char command[128];
            char notice[24];
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":true,\"fanspeed\":\"%s\"}", next_fan);
            snprintf(notice, sizeof(notice), "风速切换");
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::SwingVNext:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            static const char *const swingv[] = {"off", "auto", "highest", "high", "middle", "low", "lowest"};
            const char *next_swing = next_text(status.swingv, swingv, sizeof(swingv) / sizeof(swingv[0]));
            char command[128];
            char notice[24];
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"swingv\":\"%s\"}", next_swing);
            snprintf(notice, sizeof(notice), "上下摆风");
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::SwingHNext:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            static const char *const swingh[] = {"off", "auto", "leftMax", "left", "middle", "right", "rightMax", "wide"};
            const char *next_swing = next_text(status.swingh, swingh, sizeof(swingh) / sizeof(swingh[0]));
            char command[128];
            char notice[24];
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"swingh\":\"%s\"}", next_swing);
            snprintf(notice, sizeof(notice), "左右摆风");
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::TurboToggle:
        case LocalUiAction::QuietToggle:
        case LocalUiAction::EconoToggle:
        case LocalUiAction::LightToggle:
        case LocalUiAction::FilterToggle:
        case LocalUiAction::CleanToggle:
        case LocalUiAction::BeepToggle:
        case LocalUiAction::IFeelToggle:
        {
            if (!require_ac_profile())
            {
                break;
            }

            AirconStatus status;
            ir_.status(&status);
            const char *field = "turbo";
            const char *name = "强劲";
            bool next_value = !status.turbo;
            if (LocalUiAction::QuietToggle == action)
            {
                field = "quiet";
                name = "静音";
                next_value = !status.quiet;
            }
            else if (LocalUiAction::EconoToggle == action)
            {
                field = "econo";
                name = "节能";
                next_value = !status.econo;
            }
            else if (LocalUiAction::LightToggle == action)
            {
                field = "light";
                name = "灯光";
                next_value = !status.light;
            }
            else if (LocalUiAction::FilterToggle == action)
            {
                field = "filter";
                name = "滤网";
                next_value = !status.filter;
            }
            else if (LocalUiAction::CleanToggle == action)
            {
                field = "clean";
                name = "清洁";
                next_value = !status.clean;
            }
            else if (LocalUiAction::BeepToggle == action)
            {
                field = "beep";
                name = "蜂鸣";
                next_value = !status.beep;
            }
            else if (LocalUiAction::IFeelToggle == action)
            {
                field = "ifeel";
                name = "体感";
                next_value = !status.ifeel;
            }

            char command[128];
            char notice[24];
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"%s\":%s}", field, next_value ? "true" : "false");
            snprintf(notice, sizeof(notice), "%s %s", name, on_off_cn(next_value));
            (void) apply_local_ac_command(command, notice);
            break;
        }
        case LocalUiAction::StartLearning:
            if (ir_.is_learning())
            {
                break;
            }
            ir_.start_learning();
            ui_.notify("LEARN START");
            broadcast_ack("learn_started");
            ha_.publish_state(transport_, ir_);
            break;
        case LocalUiAction::StopLearning:
            if (!ir_.is_learning())
            {
                break;
            }
            ir_.stop_learning();
            ui_.notify("LEARN STOP");
            broadcast_ack("learn_stopped");
            broadcast_state("state");
            ha_.publish_state(transport_, ir_);
            break;
        case LocalUiAction::SelectSlot1:
            select_profile_slot(0U);
            break;
        case LocalUiAction::SelectSlot2:
            select_profile_slot(1U);
            break;
        case LocalUiAction::SelectSlot3:
            select_profile_slot(2U);
            break;
        case LocalUiAction::SelectSlot4:
            select_profile_slot(3U);
            break;
        case LocalUiAction::SlotNext:
            if (0U == APP_PROFILE_SLOT_COUNT)
            {
                break;
            }
            select_profile_slot(static_cast<uint8_t>((active_slot_ + 1U) % APP_PROFILE_SLOT_COUNT));
            break;
        case LocalUiAction::SlotPrevious:
            if (0U == APP_PROFILE_SLOT_COUNT)
            {
                break;
            }
            select_profile_slot(static_cast<uint8_t>((active_slot_ + APP_PROFILE_SLOT_COUNT - 1U) % APP_PROFILE_SLOT_COUNT));
            break;
        case LocalUiAction::ReloadSlot:
            if (0U == APP_PROFILE_SLOT_COUNT)
            {
                break;
            }
            (void) load_profile_from_slot(active_slot_, true);
            broadcast_state("state");
            ha_.publish_profile(transport_, ir_);
            ha_.publish_state(transport_, ir_);
            break;
        case LocalUiAction::ResetBle:
            ui_.notify("RESET BLE");
            transport_.reset_ble();
            broadcast_state("state");
            break;
        case LocalUiAction::ResetWifi:
            ui_.notify("RESET WIFI");
            if (!connect_configured_wifi())
            {
                transport_.reset_wifi();
            }
            last_wifi_status_version_ = transport_.wifi_status_version();
            broadcast_state("state");
            break;
        case LocalUiAction::ResetMqtt:
        {
            char lwt_topic[160];
            snprintf(lwt_topic, sizeof(lwt_topic), "%s/status", APP_MQTT_BASE_TOPIC);
            ui_.notify("RESET MQTT");
            (void) transport_.configure_mqtt(APP_MQTT_CLIENT_ID,
                                             APP_MQTT_USERNAME,
                                             APP_MQTT_PASSWORD,
                                             APP_MQTT_HOST,
                                             APP_MQTT_PORT,
                                             lwt_topic,
                                             "offline");
            last_mqtt_status_version_ = transport_.mqtt_status_version();
            broadcast_state("state");
            ha_.publish_state(transport_, ir_);
            break;
        }
        case LocalUiAction::StartWifiProvisioning:
            ui_.notify("START PROV");
            transport_.start_wifi_provisioning();
            last_wifi_status_version_ = transport_.wifi_status_version();
            broadcast_state("state");
            break;
        case LocalUiAction::BroadcastState:
            ui_.notify("SYNCED");
            broadcast_state("state");
            ha_.publish_state(transport_, ir_);
            break;
        case LocalUiAction::None:
        default:
            break;
    }
}

bool RemoteController::apply_local_ac_command(const char *json, const char *notice)
{
    char error[48];
    if (!ir_.apply_state_json(json, error, sizeof(error)))
    {
        ui_.notify((error[0] != '\0') ? error : "IR ERROR");
        broadcast_state("state");
        ha_.publish_state(transport_, ir_);
        return false;
    }

    ui_.notify(notice);
    broadcast_state("ir_tx");
    save_profile_to_flash();
    ha_.publish_profile(transport_, ir_);
    ha_.publish_state(transport_, ir_);
    return true;
}

bool RemoteController::require_ac_profile()
{
    AirconStatus status;
    ir_.status(&status);
    if (!status.valid)
    {
        ui_.notify("LEARN FIRST");
        return false;
    }
    return true;
}

void RemoteController::make_state_json(char *payload, size_t payload_size, const char *kind)
{
    if ((NULL == payload) || (0U == payload_size))
    {
        return;
    }

    ir_.state_json(payload, payload_size, kind);

    char wifi[96];
    char mqtt[80];
    transport_.wifi_json(wifi, sizeof(wifi));
    transport_.mqtt_json(mqtt, sizeof(mqtt));

    size_t len = strlen(payload);
    while ((len > 0U) && (('\n' == payload[len - 1U]) || ('\r' == payload[len - 1U])))
    {
        payload[len - 1U] = '\0';
        len--;
    }

    if ((0U == len) || ('}' != payload[len - 1U]))
    {
        return;
    }

    payload[len - 1U] = '\0';
    snprintf(payload + len - 1U,
             payload_size - (len - 1U),
             ",\"profile_slot\":{\"index\":%u,\"number\":%u,\"count\":%u},"
             "\"wifi\":%s,\"mqtt\":%s}\n",
             static_cast<unsigned int>(active_slot_),
             static_cast<unsigned int>(active_slot_ + 1U),
             static_cast<unsigned int>(APP_PROFILE_SLOT_COUNT),
             wifi,
             mqtt);
}

void RemoteController::make_diag_json(char *payload, size_t payload_size) const
{
    if ((NULL == payload) || (0U == payload_size))
    {
        return;
    }

    char wifi[96];
    char mqtt[80];
    char ha_topic_escaped[120];
    char flash_error_escaped[48];
    char at[192];
    char ui[280];
    HomeAssistantStatus ha_status;
    ProfileStoreStatus profile_status;
    transport_.wifi_json(wifi, sizeof(wifi));
    transport_.mqtt_json(mqtt, sizeof(mqtt));
    transport_.at_diagnostics_json(at, sizeof(at));
    ui_.diagnostics_json(ui, sizeof(ui));
    ha_.status(&ha_status);
    profile_store_.status(&profile_status);
    app_json_escape(ha_status.base_topic, ha_topic_escaped, sizeof(ha_topic_escaped));
    app_json_escape(profile_status.last_error, flash_error_escaped, sizeof(flash_error_escaped));
    snprintf(payload,
             payload_size,
             "{\"kind\":\"diag\",\"protocol_version\":1,\"app_mode\":\"remote_controller\","
             "\"transport\":{\"uart_baud\":%u,\"tcp_port\":%u,"
             "\"ble_service_index\":%d,\"ble_write_char_index\":%d,"
             "\"ble_notify_char_index\":%d,"
             "\"ble_notify_chunk_size\":%u,\"at\":%s,\"mqtt\":%s},"
             "\"ir\":{\"rx_pin\":\"%s\",\"tx_pin\":\"%s\","
             "\"recv_backend\":\"%s\",\"send_backend\":\"%s\","
             "\"recv_buffer_size\":%u,\"recv_timeout_ms\":%u},"
             "\"ui\":%s,"
             "\"wifi\":%s,\"home_assistant\":{\"enabled\":%s,"
             "\"mqtt_configured\":%s,\"discovery_published\":%s,"
             "\"subscriptions_ready\":%s,\"profile_restored\":%s,"
             "\"base_topic\":\"%s\"},"
             "\"profile_store\":{\"enabled\":%s,\"ready\":%s,\"restored\":%s,"
             "\"active_slot\":%u,\"slot_count\":%u,"
             "\"last_save_ok\":%s,\"jedec_id\":\"0x%06lx\","
             "\"load_count\":%lu,\"save_count\":%lu,"
             "\"last_error\":\"%s\"}}\n",
             static_cast<unsigned int>(APP_TRANSPORT_UART_BAUD),
             static_cast<unsigned int>(APP_TRANSPORT_TCP_PORT),
             transport_.ble_service_index(),
             transport_.ble_write_char_index(),
             transport_.ble_notify_char_index(),
             static_cast<unsigned int>(APP_BLE_NOTIFY_CHUNK_SIZE),
             at,
             mqtt,
             APP_STRINGIFY(APP_IR_RX_PIN),
             APP_STRINGIFY(APP_IR_TX_PIN),
             APP_IR_RECV_BACKEND,
             APP_IR_SEND_BACKEND,
             static_cast<unsigned int>(APP_IR_RECV_BUFFER_SIZE),
             static_cast<unsigned int>(APP_IR_RECV_TIMEOUT_MS),
             ui,
             wifi,
             ha_status.enabled ? "true" : "false",
             ha_status.mqtt_configured ? "true" : "false",
             ha_status.discovery_published ? "true" : "false",
             ha_status.subscriptions_ready ? "true" : "false",
             ha_status.profile_restored ? "true" : "false",
             ha_topic_escaped,
             profile_status.enabled ? "true" : "false",
             profile_status.ready ? "true" : "false",
             profile_status.restored ? "true" : "false",
             static_cast<unsigned int>(active_slot_ + 1U),
             static_cast<unsigned int>(APP_PROFILE_SLOT_COUNT),
             profile_status.last_save_ok ? "true" : "false",
             static_cast<unsigned long>(profile_status.jedec_id),
             static_cast<unsigned long>(profile_status.load_count),
             static_cast<unsigned long>(profile_status.save_count),
             flash_error_escaped);
}

bool RemoteController::load_profile_from_slot(uint8_t slot, bool show_notice)
{
    if (!profile_store_.load_slot(slot, g_profile_buffer, sizeof(g_profile_buffer)))
    {
        clear_profile_slot_summary(slot);
        ir_.clear_profile();
        if (show_notice)
        {
            ui_.notify("SLOT EMPTY");
        }
        return false;
    }

    update_profile_slot_summary_from_json(slot, g_profile_buffer);

    char error[48];
    if (!ir_.restore_state_json(g_profile_buffer, error, sizeof(error)))
    {
        clear_profile_slot_summary(slot);
        ir_.clear_profile();
        if (show_notice)
        {
            ui_.notify("PROFILE BAD");
        }
        return false;
    }

    if (show_notice)
    {
        ui_.notify("SLOT LOADED");
    }
    return true;
}

void RemoteController::select_profile_slot(uint8_t slot)
{
    if ((0U == APP_PROFILE_SLOT_COUNT) || (slot >= APP_PROFILE_SLOT_COUNT))
    {
        return;
    }

    ir_.stop_learning();
    active_slot_ = slot;
    update_local_ui_context();
    (void) load_profile_from_slot(active_slot_, true);
    broadcast_state("state");
    ha_.publish_profile(transport_, ir_);
    ha_.publish_state(transport_, ir_);
    ha_slot_state_dirty_ = true;
}

void RemoteController::start_learning_on_slot(uint8_t slot)
{
    if ((0U == APP_PROFILE_SLOT_COUNT) || (slot >= APP_PROFILE_SLOT_COUNT))
    {
        ha_.publish_ack(transport_, "bad_slot");
        return;
    }

    if (active_slot_ != slot)
    {
        select_profile_slot(slot);
    }

    ir_.start_learning();
    ui_.notify("LEARN SLOT");
    broadcast_ack("learn_started");
    ha_.publish_ack(transport_, "learn_slot_started");
    ha_.publish_state(transport_, ir_);
    ha_.publish_slot_state(transport_,
                           active_slot_,
                           APP_PROFILE_SLOT_COUNT,
                           ir_.is_learning(),
                           slot_valid_,
                           slot_protocols_);
    ha_slot_state_dirty_ = true;
}

void RemoteController::refresh_profile_slot_summaries()
{
    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        if (profile_store_.load_slot(slot, g_profile_buffer, sizeof(g_profile_buffer)))
        {
            update_profile_slot_summary_from_json(slot, g_profile_buffer);
        }
        else
        {
            clear_profile_slot_summary(slot);
        }
    }
}

void RemoteController::update_profile_slot_summary_from_json(uint8_t slot, const char *json)
{
    bool valid = false;
    char protocol[24] = {};
    if ((NULL == json) ||
        !app_json_get_bool(json, "valid", &valid) ||
        !valid ||
        !app_json_get_string(json, "protocol", protocol, sizeof(protocol)))
    {
        clear_profile_slot_summary(slot);
        return;
    }

    ui_.set_profile_slot_summary(slot, true, protocol);
    if (slot < APP_PROFILE_SLOT_COUNT)
    {
        slot_valid_[slot] = true;
        snprintf(slot_protocols_[slot], sizeof(slot_protocols_[slot]), "%s", protocol);
    }
}

void RemoteController::clear_profile_slot_summary(uint8_t slot)
{
    ui_.set_profile_slot_summary(slot, false, "");
    if (slot < APP_PROFILE_SLOT_COUNT)
    {
        slot_valid_[slot] = false;
        slot_protocols_[slot][0] = '\0';
    }
}

bool RemoteController::matches_ha_topic(const char *topic, const char *suffix) const
{
    if ((NULL == topic) || (NULL == suffix))
    {
        return false;
    }

    char expected[160];
    if ('\0' == suffix[0])
    {
        snprintf(expected, sizeof(expected), "%s", APP_MQTT_BASE_TOPIC);
    }
    else
    {
        snprintf(expected, sizeof(expected), "%s/%s", APP_MQTT_BASE_TOPIC, suffix);
    }
    return 0 == strcmp(topic, expected);
}

bool RemoteController::parse_slot_number(const char *value, uint8_t *slot) const
{
    if ((NULL == value) || (NULL == slot))
    {
        return false;
    }

    for (const char *p = value; '\0' != *p; p++)
    {
        if ((*p >= '1') && (*p <= '9'))
        {
            const uint8_t parsed_slot = static_cast<uint8_t>(*p - '1');
            if (parsed_slot < APP_PROFILE_SLOT_COUNT)
            {
                *slot = parsed_slot;
                return true;
            }
            return false;
        }
    }

    return false;
}

void RemoteController::publish_ha_slot_state_if_needed(bool force)
{
    const bool learning = ir_.is_learning();
    if (!transport_.mqtt_connected())
    {
        ha_slot_state_dirty_ = true;
        return;
    }

    if (force ||
        ha_slot_state_dirty_ ||
        (last_ha_active_slot_ != active_slot_) ||
        (last_ha_learning_ != learning))
    {
        ha_.publish_slot_state(transport_,
                               active_slot_,
                               APP_PROFILE_SLOT_COUNT,
                               learning,
                               slot_valid_,
                               slot_protocols_);
        last_ha_active_slot_ = active_slot_;
        last_ha_learning_ = learning;
        ha_slot_state_dirty_ = false;
    }
}

void RemoteController::update_local_ui_context()
{
    HomeAssistantStatus ha_status;
    ha_.status(&ha_status);
    ui_.set_home_assistant_status(ha_status);
    ui_.set_profile_slot(active_slot_, APP_PROFILE_SLOT_COUNT);
}

bool RemoteController::connect_configured_wifi()
{
    char ssid[80] = {};
    char password[80] = {};
    if (load_wifi_config(ssid, sizeof(ssid), password, sizeof(password)))
    {
        transport_.configure_wifi(ssid, password);
        return true;
    }

    if ('\0' != APP_WIFI_STA_SSID[0])
    {
        transport_.configure_wifi(APP_WIFI_STA_SSID, APP_WIFI_STA_PASSWORD);
        return true;
    }

    return false;
}

bool RemoteController::load_wifi_config(char *ssid, size_t ssid_size, char *password, size_t password_size)
{
    if ((NULL == ssid) || (0U == ssid_size) ||
        (NULL == password) || (0U == password_size))
    {
        return false;
    }

    ssid[0] = '\0';
    password[0] = '\0';
    if (!profile_store_.load_slot(APP_WIFI_CONFIG_SLOT, g_profile_buffer, sizeof(g_profile_buffer)))
    {
        return false;
    }

    char kind[24] = {};
    if (!app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) ||
        (0 != strcmp(kind, "wifi_config")) ||
        !app_json_get_string(g_profile_buffer, "ssid", ssid, ssid_size))
    {
        return false;
    }

    (void) app_json_get_string(g_profile_buffer, "password", password, password_size);
    return ('\0' != ssid[0]);
}

void RemoteController::save_wifi_config(const char *ssid, const char *password)
{
    if ((NULL == ssid) || ('\0' == ssid[0]))
    {
        return;
    }

    char stored_ssid[80] = {};
    char stored_password[80] = {};
    if (load_wifi_config(stored_ssid, sizeof(stored_ssid), stored_password, sizeof(stored_password)) &&
        (0 == strcmp(stored_ssid, ssid)) &&
        (0 == strcmp(stored_password, (NULL == password) ? "" : password)))
    {
        return;
    }

    char ssid_escaped[96];
    char password_escaped[96];
    app_json_escape(ssid, ssid_escaped, sizeof(ssid_escaped));
    app_json_escape(password, password_escaped, sizeof(password_escaped));
    snprintf(g_profile_buffer,
             sizeof(g_profile_buffer),
             "{\"kind\":\"wifi_config\",\"version\":1,\"ssid\":\"%s\",\"password\":\"%s\"}",
             ssid_escaped,
             password_escaped);

    (void) profile_store_.save_slot(APP_WIFI_CONFIG_SLOT, g_profile_buffer);
}

void RemoteController::save_wifi_config_from_transport()
{
    char ssid[80] = {};
    char password[80] = {};
    if (transport_.wifi_credentials(ssid, sizeof(ssid), password, sizeof(password)))
    {
        save_wifi_config(ssid, password);
    }
}

void RemoteController::save_profile_to_flash()
{
    AirconStatus status;
    ir_.status(&status);
    if (!status.valid)
    {
        return;
    }

    ir_.profile_json(g_profile_buffer, sizeof(g_profile_buffer));
    trim_line(g_profile_buffer);
    if (profile_store_.save_slot(active_slot_, g_profile_buffer))
    {
        ui_.set_profile_slot_summary(active_slot_, true, status.protocol);
        if (active_slot_ < APP_PROFILE_SLOT_COUNT)
        {
            slot_valid_[active_slot_] = true;
            snprintf(slot_protocols_[active_slot_],
                     sizeof(slot_protocols_[active_slot_]),
                     "%s",
                     status.protocol);
        }
        ha_slot_state_dirty_ = true;
    }
}

void RemoteController::broadcast_state(const char *kind)
{
    char payload[900];
    make_state_json(payload, sizeof(payload), kind);
    transport_.broadcast(payload);
}

void RemoteController::broadcast_ack(const char *kind)
{
    char payload[96];
    char escaped[48];
    app_json_escape(kind, escaped, sizeof(escaped));
    snprintf(payload, sizeof(payload), "{\"kind\":\"%s\",\"learning\":%s}\n", escaped, ir_.is_learning() ? "true" : "false");
    transport_.broadcast(payload);
}

void RemoteController::send_error(const TransportLink &link, const char *code)
{
    char payload[128];
    char escaped[64];
    app_json_escape(code, escaped, sizeof(escaped));
    snprintf(payload, sizeof(payload), "{\"kind\":\"error\",\"code\":\"%s\"}\n", escaped);
    transport_.send(link, payload);
}

void RemoteController::send_ack(const TransportLink &link, const char *kind)
{
    char payload[96];
    char escaped[48];
    app_json_escape(kind, escaped, sizeof(escaped));
    snprintf(payload, sizeof(payload), "{\"kind\":\"%s\",\"learning\":%s}\n", escaped, ir_.is_learning() ? "true" : "false");
    transport_.send(link, payload);
}
