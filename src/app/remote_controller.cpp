#include "app/remote_controller.h"

#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "app/app_identity.h"
#include "app/app_json.h"
#include "app/device_storage_layout.h"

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
    generic_(),
    ha_(),
    profile_store_(),
    ui_(),
    active_slot_(0U),
    persisted_active_slot_(0xFFU),
    slot_valid_(),
    slot_generic_(),
    slot_protocols_(),
    last_ha_active_slot_(0xFFU),
    last_wifi_status_version_(0U),
    last_wifi_credentials_version_(0U),
    last_mqtt_status_version_(0U),
    profile_save_pending_(false),
    profile_save_due_ms_(0U),
    controller_state_save_pending_(false),
    controller_state_save_due_ms_(0U),
    last_ha_learning_(false),
    ha_slot_state_dirty_(true),
    ha_generic_state_dirty_(true),
    deferred_ui_actions_(),
    deferred_ui_action_head_(0U),
    deferred_ui_action_tail_(0U),
    deferred_ui_action_count_(0U)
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
    LocalUiEvent event = {LocalUiAction::None, 0U};
    ui_.poll(ir_, transport_, &event);
    if (LocalUiAction::None != event.action)
    {
        (void) enqueue_ui_action(event);
        transport_.cancel_active_wait();
    }
}

bool RemoteController::enqueue_ui_action(const LocalUiEvent &event)
{
    if (LocalUiAction::None == event.action)
    {
        return true;
    }
    if (deferred_ui_action_count_ >= kDeferredUiActionCapacity)
    {
        return false;
    }

    deferred_ui_actions_[deferred_ui_action_tail_] = event;
    deferred_ui_action_tail_ = static_cast<uint8_t>((deferred_ui_action_tail_ + 1U) %
                                                    kDeferredUiActionCapacity);
    deferred_ui_action_count_++;
    return true;
}

bool RemoteController::dequeue_ui_action(LocalUiEvent *event)
{
    if ((NULL == event) || (0U == deferred_ui_action_count_))
    {
        return false;
    }

    *event = deferred_ui_actions_[deferred_ui_action_head_];
    deferred_ui_action_head_ = static_cast<uint8_t>((deferred_ui_action_head_ + 1U) %
                                                    kDeferredUiActionCapacity);
    deferred_ui_action_count_--;
    return true;
}

bool RemoteController::active_slot_is_generic() const
{
    return (active_slot_ < APP_PROFILE_SLOT_COUNT) && slot_generic_[active_slot_];
}

bool RemoteController::active_slot_accepts_aircon() const
{
    AirconStatus status;
    ir_.status(&status);
    return (active_slot_ < APP_PROFILE_SLOT_COUNT) &&
           !slot_generic_[active_slot_] &&
           (slot_valid_[active_slot_] || status.valid);
}

bool RemoteController::packet_targets_aircon(const TransportPacket &packet) const
{
    if (TransportKind::Mqtt != packet.link.kind)
    {
        return false;
    }

    char prefix[128];
    snprintf(prefix, sizeof(prefix), "%s/ac/1/", APP_MQTT_BASE_TOPIC);
    const size_t prefix_length = strlen(prefix);
    return (0 == strncmp(packet.topic, prefix, prefix_length)) ||
           matches_ha_topic(packet.topic, "learn/set");
}

void RemoteController::begin()
{
    ir_.begin();
    profile_store_.begin();
    (void) ensure_storage_layout();
    generic_.begin();
    refresh_profile_slot_summaries();
    uint8_t restored_slot = 0U;
    if (load_controller_state(&restored_slot))
    {
        active_slot_ = restored_slot;
        persisted_active_slot_ = restored_slot;
    }
    else
    {
        active_slot_ = 0U;
    }
    (void) load_profile_from_slot(active_slot_, false);

    update_local_ui_context();
    ui_.begin();
    transport_.set_idle_callback(&RemoteController::transport_idle_callback, this);
    transport_.begin();
#if APP_HA_AUTO_CONNECT_WIFI
    (void) connect_configured_wifi();
#endif
    ha_.begin(transport_);
    last_wifi_status_version_ = transport_.wifi_status_version();
    last_wifi_credentials_version_ = transport_.wifi_credentials_version();
    last_mqtt_status_version_ = transport_.mqtt_status_version();
}

bool RemoteController::ensure_storage_layout()
{
    if (profile_store_.load_slot_pair(APP_STORAGE_LAYOUT_SLOT_A,
                                      APP_STORAGE_LAYOUT_SLOT_B,
                                      g_profile_buffer,
                                      sizeof(g_profile_buffer)))
    {
        char kind[24] = {};
        int32_t version = 0;
        bool complete = false;
        if (app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) &&
            (0 == strcmp(kind, "storage_layout")) &&
            app_json_get_int(g_profile_buffer, "version", &version) &&
            (2 == version) &&
            app_json_get_bool(g_profile_buffer, "migration_complete", &complete) &&
            complete)
        {
            return true;
        }
    }

    bool migration_ok = true;
    for (uint8_t slot = 0U; slot < APP_LEGACY_PROFILE_SLOT_COUNT; slot++)
    {
        if (!profile_store_.load_slot(slot, g_profile_buffer, sizeof(g_profile_buffer)))
        {
            continue;
        }

        char kind[24] = {};
        if (app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) &&
            (0 == strcmp(kind, "generic_device")))
        {
            migration_ok = generic_.migrate_legacy_slot(slot, g_profile_buffer, profile_store_) &&
                           migration_ok;
        }
        else
        {
            migration_ok = profile_store_.save_slot_pair(app_storage::device_meta_a(slot),
                                                          app_storage::device_meta_b(slot),
                                                          g_profile_buffer) &&
                           migration_ok;
        }
    }

    if (profile_store_.load_slot(APP_LEGACY_WIFI_CONFIG_SLOT,
                                 g_profile_buffer,
                                 sizeof(g_profile_buffer)))
    {
        migration_ok = profile_store_.save_slot_pair(APP_WIFI_CONFIG_SLOT_A,
                                                      APP_WIFI_CONFIG_SLOT_B,
                                                      g_profile_buffer) &&
                       migration_ok;
    }

    if (!migration_ok)
    {
        generic_.deactivate();
        return false;
    }

    snprintf(g_profile_buffer,
             sizeof(g_profile_buffer),
             "{\"kind\":\"storage_layout\",\"version\":2,"
             "\"migration_complete\":true,\"device_slots\":%u,\"buttons_per_device\":%u}",
             static_cast<unsigned int>(APP_PROFILE_SLOT_COUNT),
             static_cast<unsigned int>(APP_GENERIC_IR_COMMAND_COUNT));
    const bool saved = profile_store_.save_slot_pair(APP_STORAGE_LAYOUT_SLOT_A,
                                                      APP_STORAGE_LAYOUT_SLOT_B,
                                                      g_profile_buffer);
    generic_.deactivate();
    return saved;
}

void RemoteController::poll()
{
    transport_.resume_waits();
    update_local_ui_context();
    LocalUiEvent immediate_event = {LocalUiAction::None, 0U};
    ui_.poll(ir_, transport_, &immediate_event);
    (void) enqueue_ui_action(immediate_event);
    LocalUiEvent event = {LocalUiAction::None, 0U};
    if (dequeue_ui_action(&event) && (LocalUiAction::None != event.action))
    {
        handle_local_action(event);
    }

    const bool generic_was_learning = generic_.is_learning();
    if (ir_.poll())
    {
        if (generic_was_learning)
        {
            char error[48];
            if (generic_.handle_capture(ir_, profile_store_, error, sizeof(error)))
            {
                (void) refresh_generic_active_slot_summary();
                ui_.notify("按键已学习");
                broadcast_state("device_learned");
                ha_generic_state_dirty_ = true;
            }
            else
            {
                ui_.notify("学习失败");
                broadcast_error(error);
            }
        }
        else
        {
            profile_save_pending_ = false;
            save_profile_to_flash();
            ui_.notify("学习成功");
            char payload[1100];
            make_state_json(payload, sizeof(payload), "ir_rx");
            transport_.broadcast(payload);
            ha_.publish_profile(transport_, ir_);
            ha_.publish_state(transport_, ir_);
            ha_slot_state_dirty_ = true;
        }
    }

    if (ir_.is_learning())
    {
        update_local_ui_context();
        return;
    }

    // The packet contains 896 bytes of topic/payload storage.  It is reused by
    // the single-threaded controller and does not need to consume call stack.
    static TransportPacket packet;
    while (transport_.poll(&packet))
    {
        bool profile_changed = false;
        if (handle_ha_generic_packet(packet))
        {
            ha_generic_state_dirty_ = true;
        }
        else if (handle_ha_slot_packet(packet))
        {
            ha_slot_state_dirty_ = true;
        }
        else if (!active_slot_accepts_aircon() && packet_targets_aircon(packet))
        {
            ha_.publish_ack(transport_, "slot_not_aircon");
        }
        else if (!ha_.handle_packet(packet, transport_, ir_, &profile_changed))
        {
            handle_packet(packet);
        }
        else if (profile_changed)
        {
            schedule_profile_save();
        }
    }

    if (profile_save_pending_ && !transport_.has_pending_packet() &&
        (static_cast<int32_t>(millis() - profile_save_due_ms_) >= 0))
    {
        flush_profile_save();
    }
    else if (controller_state_save_pending_ && !transport_.has_pending_packet() &&
             !ir_.is_learning() &&
             (static_cast<int32_t>(millis() - controller_state_save_due_ms_) >= 0))
    {
        flush_controller_state_save();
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
        ha_generic_state_dirty_ = true;
    }

    ha_.poll(transport_, ir_);
    publish_ha_slot_state_if_needed(false);
    publish_ha_generic_state_if_needed(false);

    update_local_ui_context();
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
        char payload[1100];
        make_state_json(payload, sizeof(payload), "state");
        transport_.send(packet.link, payload);
    }
    else if (0 == strcmp(kind, "diag"))
    {
        char payload[1600];
        make_diag_json(payload, sizeof(payload));
        transport_.send(packet.link, payload);
    }
    else if (0 == strcmp(kind, "device_get_state"))
    {
        char device[256];
        char payload[320];
        generic_.state_json(device, sizeof(device));
        snprintf(payload, sizeof(payload), "{\"kind\":\"device_state\",\"device\":%s}\n", device);
        transport_.send(packet.link, payload);
    }
    else if (0 == strcmp(kind, "device_set_type"))
    {
        char type[24];
        if ((!app_json_get_string(packet.payload, "device_type", type, sizeof(type)) &&
             !app_json_get_string(packet.payload, "type", type, sizeof(type))) ||
            !generic_.set_type(type, profile_store_))
        {
            send_error(packet.link, "bad_device_type");
            return;
        }
        (void) refresh_generic_active_slot_summary();
        send_ack(packet.link, "device_type_set");
        ha_generic_state_dirty_ = true;
        broadcast_state("state");
    }
    else if ((0 == strcmp(kind, "device_learn")) ||
             (0 == strcmp(kind, "device_send")) ||
             (0 == strcmp(kind, "device_clear")))
    {
        char key[24];
        GenericIrCommand command;
        if (!app_json_get_string(packet.payload, "key", key, sizeof(key)) ||
            !GenericIrDeviceService::parse_command(key, &command))
        {
            send_error(packet.link, "bad_device_key");
            return;
        }

        if (0 == strcmp(kind, "device_learn"))
        {
            if (!start_generic_learning(command))
            {
                send_error(packet.link, "device_learn_failed");
                return;
            }
            send_ack(packet.link, "device_learning");
        }
        else if (0 == strcmp(kind, "device_send"))
        {
            if (!send_generic_command(command))
            {
                send_error(packet.link, "device_send_failed");
                return;
            }
            send_ack(packet.link, "device_sent");
        }
        else
        {
            if (!generic_.clear(command, profile_store_))
            {
                send_error(packet.link, "device_clear_failed");
                return;
            }
            send_ack(packet.link, "device_cleared");
            ha_generic_state_dirty_ = true;
        }
    }
    else if (0 == strcmp(kind, "learn_start"))
    {
        if (!active_slot_accepts_aircon())
        {
            send_error(packet.link, "slot_not_aircon");
            return;
        }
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
        if (!active_slot_accepts_aircon())
        {
            send_error(packet.link, "slot_not_aircon");
            return;
        }
        char error[48];
        if (!ir_.apply_state_json(packet.payload, error, sizeof(error)))
        {
            send_error(packet.link, error);
            return;
        }

        char payload[1100];
        make_state_json(payload, sizeof(payload), "ir_tx");
        transport_.send(packet.link, payload);
        ha_.publish_ac_update(transport_, ir_, packet.payload);
        schedule_profile_save();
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

bool RemoteController::handle_ha_generic_packet(const TransportPacket &packet)
{
    if (TransportKind::Mqtt != packet.link.kind)
    {
        return false;
    }

    if (matches_ha_topic(packet.topic, "device/type/set"))
    {
        static const char *const type_values[] = {"tv", "set_top_box", "audio", "fan", "other"};
        static const char *const type_labels[] = {"电视", "机顶盒", "音响", "风扇", "其他"};
        uint8_t type_index = 0xFFU;
        if ((0 == strcmp(packet.payload, "aircon")) ||
            (0 == strcmp(packet.payload, "ac")) ||
            (0 == strcmp(packet.payload, "空调")))
        {
            type_index = 0U;
        }
        for (uint8_t i = 0U;
             (0xFFU == type_index) && (i < APP_GENERIC_IR_DEVICE_TYPE_COUNT);
             i++)
        {
            if ((0 == strcmp(packet.payload, type_values[i])) ||
                (0 == strcmp(packet.payload, type_labels[i])))
            {
                type_index = static_cast<uint8_t>(i + 1U);
            }
        }

        const bool same_aircon = (0U == type_index) &&
                                 slot_valid_[active_slot_] &&
                                 !active_slot_is_generic();
        if ((0xFFU != type_index) && (same_aircon || configure_active_slot(type_index)))
        {
            ha_.publish_ack(transport_, "device_type_set");
            ha_slot_state_dirty_ = true;
            ha_generic_state_dirty_ = true;
        }
        else
        {
            ha_.publish_ack(transport_, "bad_device_type");
        }
        return true;
    }

    if (matches_ha_topic(packet.topic, "device/name/set"))
    {
        if (generic_.rename_device(packet.payload, profile_store_))
        {
            (void) refresh_generic_active_slot_summary();
            ha_.publish_ack(transport_, "device_name_set");
            broadcast_state("state");
        }
        else
        {
            ha_.publish_ack(transport_, "bad_device_name");
        }
        return true;
    }

    if (matches_ha_topic(packet.topic, "device/button/learn_new"))
    {
        GenericIrCommand command;
        if (!generic_.next_unlearned(&command))
        {
            ui_.notify("按键已满");
            ha_.publish_ack(transport_, "device_buttons_full");
        }
        else if (start_generic_learning(command))
        {
            ha_.publish_ack(transport_, "device_learning");
        }
        else
        {
            ha_.publish_ack(transport_, "device_learn_failed");
        }
        return true;
    }

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        const GenericIrCommand command = static_cast<GenericIrCommand>(i);
        char suffix[72];
        snprintf(suffix,
                 sizeof(suffix),
                 "device/button/%u/name/set",
                 static_cast<unsigned int>(i + 1U));
        if (matches_ha_topic(packet.topic, suffix))
        {
            if (generic_.rename(command, packet.payload, profile_store_))
            {
                ha_.publish_ack(transport_, "device_button_name_set");
                broadcast_state("state");
            }
            else
            {
                ha_.publish_ack(transport_, "bad_device_button_name");
            }
            return true;
        }

        snprintf(suffix,
                 sizeof(suffix),
                 "device/button/%u/send",
                 static_cast<unsigned int>(i + 1U));
        if (matches_ha_topic(packet.topic, suffix))
        {
            if (send_generic_command(command))
            {
                ha_.publish_ack(transport_, "device_sent");
            }
            else
            {
                ha_.publish_ack(transport_, "device_send_failed");
            }
            return true;
        }

        snprintf(suffix,
                 sizeof(suffix),
                 "device/command/%s/learn",
                 GenericIrDeviceService::command_key(command));
        if (matches_ha_topic(packet.topic, suffix))
        {
            if (start_generic_learning(command))
            {
                ha_.publish_ack(transport_, "device_learning");
            }
            else
            {
                ha_.publish_ack(transport_, "device_learn_failed");
            }
            return true;
        }

        snprintf(suffix,
                 sizeof(suffix),
                 "device/command/%s/send",
                 GenericIrDeviceService::command_key(command));
        if (matches_ha_topic(packet.topic, suffix))
        {
            if (send_generic_command(command))
            {
                ha_.publish_ack(transport_, "device_sent");
            }
            else
            {
                ha_.publish_ack(transport_, "device_send_failed");
            }
            return true;
        }
    }

    return false;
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
                               slot_generic_,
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

void RemoteController::handle_local_action(const LocalUiEvent &event)
{
    const LocalUiAction action = event.action;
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
        case LocalUiAction::GenericLearnNew:
        {
            GenericIrCommand command;
            if (!generic_.next_unlearned(&command))
            {
                ui_.notify("按键已满");
                broadcast_error("device_buttons_full");
                break;
            }
            (void) start_generic_learning(command);
            break;
        }
        case LocalUiAction::GenericSend:
            if (event.value < APP_GENERIC_IR_COMMAND_COUNT)
            {
                handle_generic_action(static_cast<GenericIrCommand>(event.value));
            }
            break;
        case LocalUiAction::GenericLearn:
            if (event.value < APP_GENERIC_IR_COMMAND_COUNT)
            {
                (void) start_generic_learning(static_cast<GenericIrCommand>(event.value));
            }
            break;
        case LocalUiAction::StopLearning:
            if (!ir_.is_learning())
            {
                break;
            }
            if (generic_.is_learning())
            {
                generic_.stop_learning(ir_);
                ha_generic_state_dirty_ = true;
            }
            else
            {
                ir_.stop_learning();
            }
            ui_.notify("LEARN STOP");
            ha_slot_state_dirty_ = true;
            ha_.publish_state(transport_, ir_);
            break;
        case LocalUiAction::SelectSlot:
            select_profile_slot(event.value);
            break;
        case LocalUiAction::ConfigureSlotType:
            (void) configure_active_slot(event.value);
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

bool RemoteController::configure_active_slot(uint8_t type_index)
{
    if ((active_slot_ >= APP_PROFILE_SLOT_COUNT) || (type_index > APP_GENERIC_IR_DEVICE_TYPE_COUNT))
    {
        return false;
    }

    flush_profile_save();

    static const char *const types[] = {"tv", "set_top_box", "audio", "fan", "other"};
    if ((0U == type_index) && slot_valid_[active_slot_] && !slot_generic_[active_slot_])
    {
        if (!ir_.is_learning())
        {
            ir_.start_learning();
        }
        ui_.notify("LEARN START");
        ha_slot_state_dirty_ = true;
        update_local_ui_context();
        broadcast_state("state");
        return true;
    }
    if ((type_index > 0U) && active_slot_is_generic())
    {
        GenericIrDeviceStatus status;
        generic_.status(&status);
        if (0 == strcmp(status.type, types[type_index - 1U]))
        {
            ui_.notify("设备类型未变化");
            return true;
        }
    }

    if (generic_.is_learning())
    {
        generic_.stop_learning(ir_);
    }
    else
    {
        ir_.stop_learning();
    }

    bool saved = false;
    if (0U == type_index)
    {
        snprintf(g_profile_buffer,
                 sizeof(g_profile_buffer),
                 "{\"kind\":\"aircon_slot\",\"version\":2,\"valid\":false,\"slot\":%u}",
                 static_cast<unsigned int>(active_slot_));
        saved = profile_store_.save_slot_pair(app_storage::device_meta_a(active_slot_),
                                              app_storage::device_meta_b(active_slot_),
                                              g_profile_buffer);
        if (saved)
        {
            generic_.deactivate();
            ir_.clear_profile();
            update_profile_slot_summary_from_json(active_slot_, g_profile_buffer);
            ir_.start_learning();
            ui_.notify("LEARN START");
        }
    }
    else
    {
        saved = generic_.create_slot(active_slot_, types[type_index - 1U], profile_store_);
        if (saved && profile_store_.load_slot_pair(app_storage::device_meta_a(active_slot_),
                                                   app_storage::device_meta_b(active_slot_),
                                                   g_profile_buffer,
                                                   sizeof(g_profile_buffer)))
        {
            ir_.clear_profile();
            update_profile_slot_summary_from_json(active_slot_, g_profile_buffer);
            ui_.notify("设备类型已设置");
        }
    }

    if (!saved)
    {
        (void) load_profile_from_slot(active_slot_, false);
        ui_.notify("设备类型设置失败");
        return false;
    }

    ha_slot_state_dirty_ = true;
    ha_generic_state_dirty_ = true;
    ha_.publish_state(transport_, ir_);
    update_local_ui_context();
    broadcast_state("state");
    return true;
}

void RemoteController::handle_generic_action(GenericIrCommand command)
{
    (void) send_generic_command(command);
}

bool RemoteController::start_generic_learning(GenericIrCommand command)
{
    if (!active_slot_is_generic())
    {
        ui_.notify("请先设置设备类型");
        return false;
    }

    if (ir_.is_learning())
    {
        if (generic_.is_learning())
        {
            generic_.stop_learning(ir_);
        }
        else
        {
            ir_.stop_learning();
        }
    }

    if (!generic_.start_learning(command, ir_))
    {
        ui_.notify("学习启动失败");
        return false;
    }

    char notice[48];
    const char *button_name = generic_.button_name(command);
    snprintf(notice,
             sizeof(notice),
             "请按遥控器%s键",
             ('\0' != button_name[0]) ? button_name : GenericIrDeviceService::command_label(command));
    ui_.notify(notice);
    ha_generic_state_dirty_ = true;
    return true;
}

bool RemoteController::send_generic_command(GenericIrCommand command)
{
    char error[48];
    if (!generic_.send(command, ir_, profile_store_, error, sizeof(error)))
    {
        ui_.notify((0 == strcmp(error, "command_not_learned")) ? "按键未学习" : "发射失败");
        broadcast_error(error);
        return false;
    }

    char notice[40];
    snprintf(notice,
             sizeof(notice),
             "%s已发送",
             generic_.button_name(command));
    ui_.notify(notice);
    broadcast_state("device_tx");
    ha_generic_state_dirty_ = true;
    return true;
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
    ha_.publish_ac_update(transport_, ir_, json);
    broadcast_state("ir_tx");
    schedule_profile_save();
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
    char device[256];
    transport_.wifi_json(wifi, sizeof(wifi));
    transport_.mqtt_json(mqtt, sizeof(mqtt));
    generic_.state_json(device, sizeof(device));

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
             "\"wifi\":%s,\"mqtt\":%s,\"device\":%s}\n",
             static_cast<unsigned int>(active_slot_),
             static_cast<unsigned int>(active_slot_ + 1U),
             static_cast<unsigned int>(APP_PROFILE_SLOT_COUNT),
             wifi,
             mqtt,
             device);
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
    char device[256];
    HomeAssistantStatus ha_status;
    ProfileStoreStatus profile_status;
    transport_.wifi_json(wifi, sizeof(wifi));
    transport_.mqtt_json(mqtt, sizeof(mqtt));
    transport_.at_diagnostics_json(at, sizeof(at));
    ui_.diagnostics_json(ui, sizeof(ui));
    generic_.state_json(device, sizeof(device));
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
             "\"ac_command_count\":%lu,\"ac_command_success_count\":%lu,"
             "\"ac_command_error_count\":%lu,"
             "\"base_topic\":\"%s\"},"
             "\"profile_store\":{\"enabled\":%s,\"ready\":%s,\"restored\":%s,"
             "\"active_slot\":%u,\"slot_count\":%u,"
             "\"last_save_ok\":%s,\"jedec_id\":\"0x%06lx\","
             "\"load_count\":%lu,\"save_count\":%lu,"
             "\"last_error\":\"%s\"},\"device\":%s}\n",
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
             static_cast<unsigned long>(ha_status.ac_command_count),
             static_cast<unsigned long>(ha_status.ac_command_success_count),
             static_cast<unsigned long>(ha_status.ac_command_error_count),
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
             flash_error_escaped,
             device);
}

bool RemoteController::load_profile_from_slot(uint8_t slot, bool show_notice)
{
    if (!profile_store_.load_slot_pair(app_storage::device_meta_a(slot),
                                       app_storage::device_meta_b(slot),
                                       g_profile_buffer,
                                       sizeof(g_profile_buffer)))
    {
        clear_profile_slot_summary(slot);
        ir_.clear_profile();
        generic_.deactivate();
        if (show_notice)
        {
            ui_.notify("SLOT EMPTY");
        }
        return false;
    }

    update_profile_slot_summary_from_json(slot, g_profile_buffer);

    char kind[24] = {};
    if (app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) &&
        (0 == strcmp(kind, "generic_device")))
    {
        char type[24] = {};
        if (!app_json_get_string(g_profile_buffer, "type", type, sizeof(type)) ||
            !generic_.load_from_slot(slot, g_profile_buffer, profile_store_))
        {
            clear_profile_slot_summary(slot);
            ir_.clear_profile();
            if (show_notice)
            {
                ui_.notify("DEVICE BAD");
            }
            return false;
        }

        ir_.clear_profile();
        ha_generic_state_dirty_ = true;
        if (show_notice)
        {
            ui_.notify("DEVICE LOADED");
        }
        return true;
    }

    if (app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) &&
        (0 == strcmp(kind, "aircon_slot")))
    {
        generic_.deactivate();
        ir_.clear_profile();
        if (show_notice)
        {
            ui_.notify("请学习空调");
        }
        return true;
    }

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

    generic_.deactivate();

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

    flush_profile_save();

    if (generic_.is_learning())
    {
        generic_.stop_learning(ir_);
    }
    else
    {
        ir_.stop_learning();
    }
    active_slot_ = slot;
    schedule_controller_state_save();
    update_local_ui_context();
    (void) load_profile_from_slot(active_slot_, true);
    update_local_ui_context();
    broadcast_state("state");
    ha_.publish_profile(transport_, ir_);
    ha_.publish_state(transport_, ir_);
    ha_slot_state_dirty_ = true;
    ha_generic_state_dirty_ = true;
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

    if (!slot_valid_[slot])
    {
        ui_.notify("请先设置设备类型");
        ha_.publish_ack(transport_, "slot_type_required");
        return;
    }
    if (slot_generic_[slot])
    {
        ui_.notify("请选择设备按键学习");
        ha_.publish_ack(transport_, "generic_button_required");
        return;
    }

    flush_profile_save();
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
                           slot_generic_,
                           slot_protocols_);
    ha_slot_state_dirty_ = true;
}

void RemoteController::refresh_profile_slot_summaries()
{
    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        if (profile_store_.load_slot_pair(app_storage::device_meta_a(slot),
                                          app_storage::device_meta_b(slot),
                                          g_profile_buffer,
                                          sizeof(g_profile_buffer)))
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
    char kind[24] = {};
    if ((NULL != json) &&
        app_json_get_string(json, "kind", kind, sizeof(kind)) &&
        (0 == strcmp(kind, "aircon_slot")))
    {
        ui_.set_profile_slot_summary(slot, true, "空调未学习", false);
        if (slot < APP_PROFILE_SLOT_COUNT)
        {
            slot_valid_[slot] = true;
            slot_generic_[slot] = false;
            snprintf(slot_protocols_[slot], sizeof(slot_protocols_[slot]), "%s", "空调未学习");
        }
        return;
    }

    if ((NULL != json) &&
        app_json_get_string(json, "kind", kind, sizeof(kind)) &&
        (0 == strcmp(kind, "generic_device")))
    {
        bool valid = false;
        char type[24] = {};
        char device_name[24] = {};
        if (!app_json_get_bool(json, "valid", &valid) || !valid ||
            !app_json_get_string(json, "type", type, sizeof(type)))
        {
            clear_profile_slot_summary(slot);
            return;
        }
        if (!app_json_get_string(json, "device_name", device_name, sizeof(device_name)) ||
            ('\0' == device_name[0]))
        {
            snprintf(device_name,
                     sizeof(device_name),
                     "%s",
                     GenericIrDeviceService::type_label(type));
        }

        ui_.set_profile_slot_summary(slot, true, device_name, true);
        if (slot < APP_PROFILE_SLOT_COUNT)
        {
            slot_valid_[slot] = true;
            slot_generic_[slot] = true;
            snprintf(slot_protocols_[slot], sizeof(slot_protocols_[slot]), "%s", device_name);
        }
        return;
    }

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

    ui_.set_profile_slot_summary(slot, true, protocol, false);
    if (slot < APP_PROFILE_SLOT_COUNT)
    {
        slot_valid_[slot] = true;
        slot_generic_[slot] = false;
        snprintf(slot_protocols_[slot], sizeof(slot_protocols_[slot]), "%s", protocol);
    }
}

void RemoteController::clear_profile_slot_summary(uint8_t slot)
{
    ui_.set_profile_slot_summary(slot, false, "", false);
    if (slot < APP_PROFILE_SLOT_COUNT)
    {
        slot_valid_[slot] = false;
        slot_generic_[slot] = false;
        slot_protocols_[slot][0] = '\0';
    }
}

bool RemoteController::refresh_generic_active_slot_summary()
{
    if ((active_slot_ >= APP_PROFILE_SLOT_COUNT) || !active_slot_is_generic())
    {
        return false;
    }

    ir_.clear_profile();

    GenericIrDeviceStatus status;
    generic_.status(&status);
    const char *summary = ('\0' != status.device_name[0]) ? status.device_name : status.type_label;
    ui_.set_profile_slot_summary(active_slot_, true, summary, true);
    slot_valid_[active_slot_] = true;
    slot_generic_[active_slot_] = true;
    snprintf(slot_protocols_[active_slot_], sizeof(slot_protocols_[active_slot_]), "%s", summary);
    ha_slot_state_dirty_ = true;
    ha_generic_state_dirty_ = true;
    return true;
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
        if ((*p >= '0') && (*p <= '9'))
        {
            uint32_t number = 0U;
            while ((*p >= '0') && (*p <= '9'))
            {
                number = (number * 10U) + static_cast<uint32_t>(*p - '0');
                p++;
            }
            if ((number >= 1U) && (number <= APP_PROFILE_SLOT_COUNT))
            {
                *slot = static_cast<uint8_t>(number - 1U);
                return true;
            }
            return false;
        }
    }

    return false;
}

void RemoteController::publish_ha_slot_state_if_needed(bool force)
{
    const bool learning = (IrLearningMode::Aircon == ir_.learning_mode());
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
                               slot_generic_,
                               slot_protocols_);
        last_ha_active_slot_ = active_slot_;
        last_ha_learning_ = learning;
        ha_slot_state_dirty_ = false;
    }
}

void RemoteController::publish_ha_generic_state_if_needed(bool force)
{
    if (!transport_.mqtt_connected())
    {
        ha_generic_state_dirty_ = true;
        return;
    }

    if (force || ha_generic_state_dirty_)
    {
        GenericIrDeviceStatus status;
        generic_.status(&status);
        if (!active_slot_is_generic())
        {
            memset(&status, 0, sizeof(status));
            snprintf(status.type, sizeof(status.type), "%s", "aircon");
            snprintf(status.type_label,
                     sizeof(status.type_label),
                     "%s",
                     slot_valid_[active_slot_] ? "空调" : "未设置");
            snprintf(status.device_name,
                     sizeof(status.device_name),
                     "%s",
                     slot_valid_[active_slot_] ? "空调" : "未设置");
        }
        ha_generic_state_dirty_ = !ha_.publish_generic_state(transport_, status);
    }
}

void RemoteController::update_local_ui_context()
{
    HomeAssistantStatus ha_status;
    ha_.status(&ha_status);
    ui_.set_home_assistant_status(ha_status);
    ui_.set_profile_slot(active_slot_, APP_PROFILE_SLOT_COUNT);
    GenericIrDeviceStatus generic_status;
    generic_.status(&generic_status);
    ui_.set_generic_device_status(generic_status);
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
    if (!profile_store_.load_slot_pair(APP_WIFI_CONFIG_SLOT_A,
                                       APP_WIFI_CONFIG_SLOT_B,
                                       g_profile_buffer,
                                       sizeof(g_profile_buffer)))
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

    (void) profile_store_.save_slot_pair(APP_WIFI_CONFIG_SLOT_A,
                                         APP_WIFI_CONFIG_SLOT_B,
                                         g_profile_buffer);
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

bool RemoteController::load_controller_state(uint8_t *active_slot)
{
    if (NULL == active_slot)
    {
        return false;
    }

    if (!profile_store_.load_slot_pair(APP_CONTROLLER_STATE_SLOT_A,
                                       APP_CONTROLLER_STATE_SLOT_B,
                                       g_profile_buffer,
                                       sizeof(g_profile_buffer)))
    {
        return false;
    }

    char kind[24] = {};
    int32_t stored_slot = -1;
    int32_t version = 0;
    if (!app_json_get_string(g_profile_buffer, "kind", kind, sizeof(kind)) ||
        (0 != strcmp(kind, "controller_state")) ||
        !app_json_get_int(g_profile_buffer, "version", &version) ||
        (1 != version) ||
        !app_json_get_int(g_profile_buffer, "active_slot", &stored_slot) ||
        (stored_slot < 0) ||
        (stored_slot >= static_cast<int32_t>(APP_PROFILE_SLOT_COUNT)))
    {
        return false;
    }

    *active_slot = static_cast<uint8_t>(stored_slot);
    return true;
}

void RemoteController::schedule_controller_state_save()
{
    if (persisted_active_slot_ == active_slot_)
    {
        controller_state_save_pending_ = false;
        return;
    }

    controller_state_save_pending_ = true;
    controller_state_save_due_ms_ = millis() + kControllerStateSaveDelayMs;
}

void RemoteController::flush_controller_state_save()
{
    if (!controller_state_save_pending_)
    {
        return;
    }
    if (persisted_active_slot_ == active_slot_)
    {
        controller_state_save_pending_ = false;
        return;
    }

    snprintf(g_profile_buffer,
             sizeof(g_profile_buffer),
             "{\"kind\":\"controller_state\",\"version\":1,\"active_slot\":%u}",
             static_cast<unsigned int>(active_slot_));
    if (profile_store_.save_slot_pair(APP_CONTROLLER_STATE_SLOT_A,
                                      APP_CONTROLLER_STATE_SLOT_B,
                                      g_profile_buffer))
    {
        persisted_active_slot_ = active_slot_;
        controller_state_save_pending_ = false;
    }
    else
    {
        controller_state_save_due_ms_ = millis() + kControllerStateSaveRetryMs;
    }
}

void RemoteController::schedule_profile_save()
{
    profile_save_pending_ = true;
    profile_save_due_ms_ = millis() + kProfileSaveDelayMs;
}

void RemoteController::flush_profile_save()
{
    if (!profile_save_pending_)
    {
        return;
    }

    profile_save_pending_ = false;
    save_profile_to_flash();
    ha_.publish_profile(transport_, ir_);
    ha_.publish_state(transport_, ir_);
}

void RemoteController::save_profile_to_flash()
{
    AirconStatus status;
    ir_.status(&status);
    if (!status.valid || (active_slot_ >= APP_PROFILE_SLOT_COUNT) ||
        slot_generic_[active_slot_])
    {
        return;
    }

    // The learned profile is already usable in RAM.  Update the runtime slot
    // metadata before touching flash so a persistence failure cannot make HA
    // reject a valid air-conditioner command during the current boot.
    const bool summary_changed = !slot_valid_[active_slot_] ||
                                 slot_generic_[active_slot_] ||
                                 (0 != strcmp(slot_protocols_[active_slot_], status.protocol));
    if (summary_changed)
    {
        ui_.set_profile_slot_summary(active_slot_, true, status.protocol, false);
        slot_valid_[active_slot_] = true;
        slot_generic_[active_slot_] = false;
        snprintf(slot_protocols_[active_slot_],
                 sizeof(slot_protocols_[active_slot_]),
                 "%s",
                 status.protocol);
        ha_slot_state_dirty_ = true;
    }

    ir_.profile_json(g_profile_buffer, sizeof(g_profile_buffer));
    trim_line(g_profile_buffer);
    (void) profile_store_.save_slot_pair(app_storage::device_meta_a(active_slot_),
                                         app_storage::device_meta_b(active_slot_),
                                         g_profile_buffer);
}

void RemoteController::broadcast_state(const char *kind)
{
    char payload[1100];
    make_state_json(payload, sizeof(payload), kind);
    transport_.broadcast(payload);
}

void RemoteController::broadcast_error(const char *code)
{
    char payload[128];
    char escaped[64];
    app_json_escape(code, escaped, sizeof(escaped));
    snprintf(payload, sizeof(payload), "{\"kind\":\"error\",\"code\":\"%s\"}\n", escaped);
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
