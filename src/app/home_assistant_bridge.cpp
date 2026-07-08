#include "app/home_assistant_bridge.h"

#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "app/app_board_config.h"
#include "app/app_json.h"

namespace
{
const uint32_t kInitialMqttConnectDelayMs = 3000U;
const uint32_t kMqttReconnectDelayMs = 15000U;

const char *const kBoolFields[] = {"quiet", "turbo", "econo", "light", "filter", "clean", "beep", "ifeel"};
const char *const kBoolNames[] = {"Quiet", "Turbo", "Econo", "Light", "Filter", "Clean", "Beep", "I Feel"};

struct HomeAssistantScratch
{
    char device_json[320];
    char availability_topic[160];
    char topic[180];
    char payload[1900];
    char name[96];
    char object_id[120];
    char command_topic[160];
    char state_topic[160];
    char availability_escaped[180];
    char name_escaped[96];
    char object_escaped[120];
    char command_escaped[160];
    char state_escaped[160];
    char state_json[900];
    char profile[760];
};

HomeAssistantScratch g_ha_scratch;

const char *on_off(bool value)
{
    return value ? "ON" : "OFF";
}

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

bool payload_is_on(const char *payload)
{
    return (0 == irremote_ra_strcasecmp(payload, "ON")) ||
           (0 == irremote_ra_strcasecmp(payload, "true")) ||
           (0 == strcmp(payload, "1"));
}

bool payload_is_off(const char *payload)
{
    return (0 == irremote_ra_strcasecmp(payload, "OFF")) ||
           (0 == irremote_ra_strcasecmp(payload, "false")) ||
           (0 == strcmp(payload, "0"));
}

void publish_string(EspAtTransport &transport, const char *topic, const char *payload, bool retain)
{
    (void) transport.mqtt_publish(topic, (NULL == payload) ? "" : payload, retain);
}

void publish_bool_state(EspAtTransport &transport, const char *topic, bool value)
{
    publish_string(transport, topic, on_off(value), true);
}

void make_device_json(char *out, size_t out_size)
{
    char device_name[96];
    char client_id[96];
    app_json_escape(APP_HA_DEVICE_NAME, device_name, sizeof(device_name));
    app_json_escape(APP_MQTT_CLIENT_ID, client_id, sizeof(client_id));
    snprintf(out,
             out_size,
             "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"%s\","
             "\"manufacturer\":\"Custom\",\"model\":\"RA4M2 IR Bridge\"}",
             client_id,
             device_name);
}

void make_ac_json(char *out, size_t out_size, const char *field, const char *value, bool quote)
{
    if (quote)
    {
        char escaped[80];
        app_json_escape(value, escaped, sizeof(escaped));
        snprintf(out, out_size, "{\"kind\":\"ac_set\",\"%s\":\"%s\"}", field, escaped);
    }
    else
    {
        snprintf(out, out_size, "{\"kind\":\"ac_set\",\"%s\":%s}", field, value);
    }
}

void make_bool_ac_json(char *out, size_t out_size, const char *field, bool value)
{
    snprintf(out, out_size, "{\"kind\":\"ac_set\",\"%s\":%s}", field, value ? "true" : "false");
}

void publish_switch_discovery(EspAtTransport &transport,
                              const char *object_id,
                              const char *name,
                              const char *command_topic,
                              const char *state_topic,
                              const char *availability_topic,
                              const char *device_json)
{
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/switch/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"state_topic\":\"%s\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             g_ha_scratch.state_escaped,
             device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
}

void publish_select_discovery(EspAtTransport &transport,
                              const char *object_id,
                              const char *name,
                              const char *command_topic,
                              const char *state_topic,
                              const char *availability_topic,
                              const char *options_json,
                              const char *device_json)
{
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/select/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"state_topic\":\"%s\",\"options\":%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             g_ha_scratch.state_escaped,
             options_json,
             device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
}
}

HomeAssistantBridge::HomeAssistantBridge() :
    mqtt_configured_(false),
    discovery_published_(false),
    subscriptions_ready_(false),
    profile_restored_(false),
    next_mqtt_connect_ms_(0U),
    last_mqtt_status_version_(0U)
{
}

void HomeAssistantBridge::begin(EspAtTransport &transport)
{
    if (!should_enable())
    {
        return;
    }

#if APP_HA_AUTO_CONNECT_WIFI
    if ('\0' != APP_WIFI_STA_SSID[0])
    {
        transport.configure_wifi(APP_WIFI_STA_SSID, APP_WIFI_STA_PASSWORD);
    }
#else
    (void) transport;
#endif

    next_mqtt_connect_ms_ = millis() + kInitialMqttConnectDelayMs;
}

void HomeAssistantBridge::poll(EspAtTransport &transport, AirconIrService &ir)
{
    if (!should_enable())
    {
        return;
    }

    const uint32_t mqtt_status_version = transport.mqtt_status_version();
    if (mqtt_status_version != last_mqtt_status_version_)
    {
        last_mqtt_status_version_ = mqtt_status_version;
        if (!transport.mqtt_connected())
        {
            mqtt_configured_ = false;
            discovery_published_ = false;
            subscriptions_ready_ = false;
            profile_restored_ = false;
            next_mqtt_connect_ms_ = millis() + kMqttReconnectDelayMs;
        }
    }

    ensure_mqtt(transport);

    if (!transport.mqtt_connected())
    {
        return;
    }

    if (!subscriptions_ready_)
    {
        subscribe_commands(transport);
    }

    if (!discovery_published_)
    {
        publish_availability(transport, true);
        publish_discovery(transport);
        publish_state(transport, ir);
    }
}

bool HomeAssistantBridge::handle_packet(const TransportPacket &packet,
                                        EspAtTransport &transport,
                                        AirconIrService &ir,
                                        bool *profile_changed)
{
    if (TransportKind::Mqtt != packet.link.kind)
    {
        return false;
    }

    if (!apply_command(packet.topic, packet.payload, transport, ir, profile_changed))
    {
        publish_error(transport, "unknown_mqtt_topic");
    }
    return true;
}

void HomeAssistantBridge::publish_state(EspAtTransport &transport, const AirconIrService &ir)
{
    if (!should_enable() || !transport.mqtt_connected())
    {
        return;
    }

    ir.state_json(g_ha_scratch.state_json, sizeof(g_ha_scratch.state_json), "state");
    trim_line(g_ha_scratch.state_json);

    AirconStatus status;
    ir.status(&status);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/state");
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.state_json, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/attributes");
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.state_json, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/mode/state");
    if (!status.valid || !status.power || (0 == strcmp(status.mode, "off")))
    {
        publish_string(transport, g_ha_scratch.topic, "off", true);
    }
    else if (0 == strcmp(status.mode, "fan"))
    {
        publish_string(transport, g_ha_scratch.topic, "fan_only", true);
    }
    else
    {
        publish_string(transport, g_ha_scratch.topic, status.mode, true);
    }

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/power/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.valid && status.power);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/temperature/state");
    snprintf(g_ha_scratch.payload, sizeof(g_ha_scratch.payload), "%d", static_cast<int>(status.degrees + 0.5f));
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/fan/state");
    publish_string(transport, g_ha_scratch.topic, status.fanspeed, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingv/state");
    publish_string(transport, g_ha_scratch.topic, status.swingv, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingh/state");
    publish_string(transport, g_ha_scratch.topic, status.swingh, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/quiet/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.quiet);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/turbo/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.turbo);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/econo/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.econo);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/light/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.light);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/filter/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.filter);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/clean/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.clean);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/beep/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.beep);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/ifeel/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.ifeel);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "learn/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.learning);
}

void HomeAssistantBridge::publish_profile(EspAtTransport &transport, const AirconIrService &ir)
{
    if (!should_enable() || !transport.mqtt_connected())
    {
        return;
    }

    ir.profile_json(g_ha_scratch.profile, sizeof(g_ha_scratch.profile));
    trim_line(g_ha_scratch.profile);
    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/profile");
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.profile, true);
}

void HomeAssistantBridge::publish_ack(EspAtTransport &transport, const char *kind)
{
    if (!transport.mqtt_connected())
    {
        return;
    }

    char topic[160];
    make_topic(topic, sizeof(topic), "event");
    publish_string(transport, topic, (NULL == kind) ? "" : kind, false);
}

void HomeAssistantBridge::status(HomeAssistantStatus *out) const
{
    if (NULL == out)
    {
        return;
    }

    memset(out, 0, sizeof(*out));
    out->enabled = should_enable();
    out->mqtt_configured = mqtt_configured_;
    out->discovery_published = discovery_published_;
    out->subscriptions_ready = subscriptions_ready_;
    out->profile_restored = profile_restored_;
    snprintf(out->base_topic, sizeof(out->base_topic), "%s", APP_MQTT_BASE_TOPIC);
}

bool HomeAssistantBridge::should_enable() const
{
#if APP_MQTT_ENABLE
    return ('\0' != APP_MQTT_HOST[0]);
#else
    return false;
#endif
}

void HomeAssistantBridge::ensure_mqtt(EspAtTransport &transport)
{
    if (!should_enable() || !APP_HA_AUTO_CONNECT_MQTT || transport.mqtt_connected())
    {
        return;
    }

    TransportStatus status;
    transport.status(&status);
    if ('\0' == status.station_ip[0])
    {
        return;
    }

    const uint32_t now = millis();
    if (static_cast<int32_t>(now - next_mqtt_connect_ms_) < 0)
    {
        return;
    }

    char lwt_topic[160];
    make_topic(lwt_topic, sizeof(lwt_topic), "status");
    mqtt_configured_ = transport.configure_mqtt(APP_MQTT_CLIENT_ID,
                                                APP_MQTT_USERNAME,
                                                APP_MQTT_PASSWORD,
                                                APP_MQTT_HOST,
                                                APP_MQTT_PORT,
                                                lwt_topic,
                                                "offline");
    next_mqtt_connect_ms_ = now + kMqttReconnectDelayMs;
}

void HomeAssistantBridge::publish_discovery(EspAtTransport &transport)
{
    make_device_json(g_ha_scratch.device_json, sizeof(g_ha_scratch.device_json));
    make_topic(g_ha_scratch.availability_topic, sizeof(g_ha_scratch.availability_topic), "status");
    app_json_escape(g_ha_scratch.availability_topic,
                    g_ha_scratch.availability_escaped,
                    sizeof(g_ha_scratch.availability_escaped));
    app_json_escape(APP_HA_AC1_NAME, g_ha_scratch.name, sizeof(g_ha_scratch.name));
    app_json_escape(APP_HA_AC1_OBJECT_ID, g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id));

    snprintf(g_ha_scratch.topic,
             sizeof(g_ha_scratch.topic),
             "%s/climate/%s/config",
             APP_HA_DISCOVERY_PREFIX,
             APP_HA_AC1_OBJECT_ID);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s_climate\",\"object_id\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\","
             "\"mode_command_topic\":\"%s/ac/1/mode/set\","
             "\"mode_state_topic\":\"%s/ac/1/mode/state\","
             "\"modes\":[\"off\",\"auto\",\"cool\",\"heat\",\"dry\",\"fan_only\"],"
             "\"temperature_command_topic\":\"%s/ac/1/temperature/set\","
             "\"temperature_state_topic\":\"%s/ac/1/temperature/state\","
             "\"min_temp\":16,\"max_temp\":30,\"temp_step\":1,\"precision\":1,"
             "\"fan_mode_command_topic\":\"%s/ac/1/fan/set\","
             "\"fan_mode_state_topic\":\"%s/ac/1/fan/state\","
             "\"fan_modes\":[\"auto\",\"min\",\"low\",\"medium\",\"high\",\"max\"],"
             "\"swing_mode_command_topic\":\"%s/ac/1/swingv/set\","
             "\"swing_mode_state_topic\":\"%s/ac/1/swingv/state\","
             "\"swing_modes\":[\"off\",\"auto\",\"highest\",\"high\",\"middle\",\"low\",\"lowest\"],"
             "\"power_command_topic\":\"%s/ac/1/power/set\","
             "\"power_state_topic\":\"%s/ac/1/power/state\","
             "\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
             "\"json_attributes_topic\":\"%s/ac/1/attributes\",%s}",
             g_ha_scratch.name,
             g_ha_scratch.object_id,
             g_ha_scratch.object_id,
             g_ha_scratch.availability_escaped,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             APP_MQTT_BASE_TOPIC,
             g_ha_scratch.device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);

    for (size_t i = 0U; i < (sizeof(kBoolFields) / sizeof(kBoolFields[0])); i++)
    {
        snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_%s", APP_HA_AC1_OBJECT_ID, kBoolFields[i]);
        snprintf(g_ha_scratch.command_topic,
                 sizeof(g_ha_scratch.command_topic),
                 "%s/ac/1/%s/set",
                 APP_MQTT_BASE_TOPIC,
                 kBoolFields[i]);
        snprintf(g_ha_scratch.state_topic,
                 sizeof(g_ha_scratch.state_topic),
                 "%s/ac/1/%s/state",
                 APP_MQTT_BASE_TOPIC,
                 kBoolFields[i]);
        publish_switch_discovery(transport,
                                 g_ha_scratch.object_id,
                                 kBoolNames[i],
                                 g_ha_scratch.command_topic,
                                 g_ha_scratch.state_topic,
                                 g_ha_scratch.availability_topic,
                                 g_ha_scratch.device_json);
    }

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/learn/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/learn/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_learn", APP_HA_AC1_OBJECT_ID);
    publish_switch_discovery(transport,
                             g_ha_scratch.object_id,
                             "Learn IR",
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/ac/1/swingh/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/ac/1/swingh/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_swingh", APP_HA_AC1_OBJECT_ID);
    publish_select_discovery(transport,
                             g_ha_scratch.object_id,
                             "Horizontal Swing",
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "[\"off\",\"auto\",\"leftMax\",\"left\",\"middle\",\"right\",\"rightMax\",\"wide\"]",
                             g_ha_scratch.device_json);

    discovery_published_ = true;
}

void HomeAssistantBridge::publish_availability(EspAtTransport &transport, bool online)
{
    char topic[160];
    make_topic(topic, sizeof(topic), "status");
    publish_string(transport, topic, online ? "online" : "offline", true);
}

void HomeAssistantBridge::subscribe_commands(EspAtTransport &transport)
{
    char topic[160];
    make_topic(topic, sizeof(topic), "ac/1/+/set");
    const bool ac_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "learn/set");
    const bool learn_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "ac/1/profile");
    const bool profile_subscribed = transport.mqtt_subscribe(topic);
    subscriptions_ready_ = ac_subscribed && learn_subscribed && profile_subscribed;
}

void HomeAssistantBridge::publish_error(EspAtTransport &transport, const char *code)
{
    char topic[160];
    make_topic(topic, sizeof(topic), "error");
    publish_string(transport, topic, (NULL == code) ? "unknown" : code, false);
}

bool HomeAssistantBridge::apply_command(const char *topic,
                                        const char *payload,
                                        EspAtTransport &transport,
                                        AirconIrService &ir,
                                        bool *profile_changed)
{
    char value[160];
    snprintf(value, sizeof(value), "%s", (NULL == payload) ? "" : payload);
    trim_line(value);

    if (matches_topic(topic, "learn/set"))
    {
        if (payload_is_on(value))
        {
            ir.start_learning();
        }
        else if (payload_is_off(value))
        {
            ir.stop_learning();
        }
        else
        {
            publish_error(transport, "bad_learn_payload");
            return true;
        }

        publish_state(transport, ir);
        return true;
    }

    if (matches_topic(topic, "ac/1/profile"))
    {
        return restore_profile(value, transport, ir, profile_changed);
    }

    char command[320];
    if (matches_topic(topic, "ac/1/json/set"))
    {
        return apply_ac_json(value, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/mode/set"))
    {
        if (0 == strcmp(value, "off"))
        {
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":false,\"mode\":\"off\"}");
        }
        else if (0 == strcmp(value, "fan_only"))
        {
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"fan\"}");
        }
        else
        {
            char escaped[48];
            app_json_escape(value, escaped, sizeof(escaped));
            snprintf(command, sizeof(command), "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"%s\"}", escaped);
        }
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/power/set"))
    {
        if (!payload_is_on(value) && !payload_is_off(value))
        {
            publish_error(transport, "bad_power_payload");
            return true;
        }
        make_bool_ac_json(command, sizeof(command), "power", payload_is_on(value));
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/temperature/set"))
    {
        make_ac_json(command, sizeof(command), "degrees", value, false);
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/fan/set"))
    {
        make_ac_json(command, sizeof(command), "fanspeed", value, true);
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/swingv/set"))
    {
        make_ac_json(command, sizeof(command), "swingv", value, true);
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/swingh/set"))
    {
        make_ac_json(command, sizeof(command), "swingh", value, true);
        return apply_ac_json(command, transport, ir, profile_changed);
    }

    const char *bool_fields[] = {"quiet", "turbo", "econo", "light", "filter", "clean", "beep", "ifeel"};
    for (size_t i = 0U; i < (sizeof(bool_fields) / sizeof(bool_fields[0])); i++)
    {
        char suffix[48];
        snprintf(suffix, sizeof(suffix), "ac/1/%s/set", bool_fields[i]);
        if (matches_topic(topic, suffix))
        {
            if (!payload_is_on(value) && !payload_is_off(value))
            {
                publish_error(transport, "bad_switch_payload");
                return true;
            }
            make_bool_ac_json(command, sizeof(command), bool_fields[i], payload_is_on(value));
            return apply_ac_json(command, transport, ir, profile_changed);
        }
    }

    return false;
}

bool HomeAssistantBridge::apply_ac_json(const char *json,
                                        EspAtTransport &transport,
                                        AirconIrService &ir,
                                        bool *profile_changed)
{
    char error[48];
    if (!ir.apply_state_json(json, error, sizeof(error)))
    {
        publish_error(transport, error);
        publish_state(transport, ir);
        return true;
    }

    if (NULL != profile_changed)
    {
        *profile_changed = true;
    }
    publish_profile(transport, ir);
    publish_state(transport, ir);
    return true;
}

bool HomeAssistantBridge::restore_profile(const char *json,
                                          EspAtTransport &transport,
                                          AirconIrService &ir,
                                          bool *profile_changed)
{
    bool valid = false;
    (void) app_json_get_bool(json, "valid", &valid);
    if (!valid)
    {
        ir.clear_profile();
        profile_restored_ = false;
        publish_ack(transport, "profile_cleared");
        publish_state(transport, ir);
        return true;
    }

    char error[48];
    if (!ir.restore_state_json(json, error, sizeof(error)))
    {
        publish_error(transport, error);
        return true;
    }

    profile_restored_ = true;
    if (NULL != profile_changed)
    {
        *profile_changed = true;
    }
    publish_ack(transport, "profile_restored");
    publish_state(transport, ir);
    return true;
}

bool HomeAssistantBridge::matches_topic(const char *topic, const char *suffix) const
{
    char expected[160];
    make_topic(expected, sizeof(expected), suffix);
    return (NULL != topic) && (0 == strcmp(topic, expected));
}

void HomeAssistantBridge::make_topic(char *out, size_t out_size, const char *suffix) const
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    if ((NULL == suffix) || ('\0' == suffix[0]))
    {
        snprintf(out, out_size, "%s", APP_MQTT_BASE_TOPIC);
    }
    else
    {
        snprintf(out, out_size, "%s/%s", APP_MQTT_BASE_TOPIC, suffix);
    }
}
