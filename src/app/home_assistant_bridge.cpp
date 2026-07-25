#include "app/home_assistant_bridge.h"

#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "app/app_board_config.h"
#include "app/app_identity.h"
#include "app/app_json.h"

#undef APP_MQTT_CLIENT_ID
#undef APP_MQTT_BASE_TOPIC
#undef APP_HA_DEVICE_NAME
#undef APP_HA_AC1_NAME
#undef APP_HA_AC1_OBJECT_ID
#define APP_MQTT_CLIENT_ID (app_identity_get()->mqtt_client_id)
#define APP_MQTT_BASE_TOPIC (app_identity_get()->mqtt_base_topic)
#define APP_HA_DEVICE_NAME (app_identity_get()->ha_device_name)
#define APP_HA_AC1_NAME (app_identity_get()->ha_ac1_name)
#define APP_HA_AC1_OBJECT_ID (app_identity_get()->ha_ac1_object_id)

namespace
{
const uint32_t kInitialMqttConnectDelayMs = 3000U;
const uint32_t kMqttReconnectDelayMs = 15000U;
const uint32_t kSubscriptionRetryDelayMs = 5000U;
const uint32_t kAcStateSettleDelayMs = 500U;
const uint8_t kAcStateTopicCount = 22U;
const uint8_t kSlotStateFixedTopicCount = 3U;
const uint16_t kGenericStateFixedTopicCount = 6U;
const uint8_t kSlotStateTopicCount = kSlotStateFixedTopicCount + APP_PROFILE_SLOT_COUNT;
const uint16_t kGenericStateTopicCount = kGenericStateFixedTopicCount +
                                         (APP_GENERIC_IR_COMMAND_COUNT * 3U);
const uint8_t kGenericDiscoveryTopicCount = APP_GENERIC_IR_COMMAND_COUNT * 2U;
const uint8_t kPublishLaneCount = 4U;

const char *const kBoolFields[] = {"quiet", "turbo", "econo", "light", "filter", "clean", "beep", "ifeel"};
const char *const kBoolIcons[] = {"mdi:volume-off", "mdi:fan-speed-3", "mdi:leaf", "mdi:lightbulb",
                                  "mdi:air-filter", "mdi:spray-bottle", "mdi:volume-high", "mdi:account-heart"};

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
bool g_track_publish_result = false;
bool g_publish_result = true;
bool g_static_discovery_scan = false;
uint16_t g_static_discovery_target = 0U;
uint16_t g_static_discovery_visit = 0U;
bool g_static_discovery_target_seen = false;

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

const char *ha_fan_mode(const char *value)
{
    if (0 == strcmp(value, "auto")) { return "自动"; }
    if (0 == strcmp(value, "min")) { return "最小"; }
    if (0 == strcmp(value, "low")) { return "低"; }
    if (0 == strcmp(value, "medium")) { return "中"; }
    if (0 == strcmp(value, "mediumHigh")) { return "中高"; }
    if (0 == strcmp(value, "high")) { return "高"; }
    if (0 == strcmp(value, "max")) { return "最大"; }
    return value;
}

const char *ac_fan_mode(const char *value)
{
    if (0 == strcmp(value, "自动")) { return "auto"; }
    if (0 == strcmp(value, "最小")) { return "min"; }
    if (0 == strcmp(value, "低")) { return "low"; }
    if (0 == strcmp(value, "中")) { return "medium"; }
    if (0 == strcmp(value, "中高")) { return "mediumHigh"; }
    if (0 == strcmp(value, "高")) { return "high"; }
    if (0 == strcmp(value, "最大")) { return "max"; }
    return value;
}

const char *ha_swingv_mode(const char *value)
{
    if (0 == strcmp(value, "off")) { return "关闭"; }
    if (0 == strcmp(value, "auto")) { return "自动"; }
    if (0 == strcmp(value, "highest")) { return "最高"; }
    if (0 == strcmp(value, "high")) { return "偏高"; }
    if (0 == strcmp(value, "upperMiddle")) { return "中上"; }
    if (0 == strcmp(value, "middle")) { return "中间"; }
    if (0 == strcmp(value, "low")) { return "偏低"; }
    if (0 == strcmp(value, "lowest")) { return "最低"; }
    return value;
}

const char *ac_swingv_mode(const char *value)
{
    if (0 == strcmp(value, "关闭")) { return "off"; }
    if (0 == strcmp(value, "自动")) { return "auto"; }
    if (0 == strcmp(value, "最高")) { return "highest"; }
    if (0 == strcmp(value, "偏高")) { return "high"; }
    if (0 == strcmp(value, "中上")) { return "upperMiddle"; }
    if (0 == strcmp(value, "中间")) { return "middle"; }
    if (0 == strcmp(value, "偏低")) { return "low"; }
    if (0 == strcmp(value, "最低")) { return "lowest"; }
    return value;
}

const char *ha_swingh_mode(const char *value)
{
    if (0 == strcmp(value, "off")) { return "关闭"; }
    if (0 == strcmp(value, "auto")) { return "自动"; }
    if (0 == strcmp(value, "leftMax")) { return "最左"; }
    if (0 == strcmp(value, "left")) { return "左"; }
    if (0 == strcmp(value, "middle")) { return "中间"; }
    if (0 == strcmp(value, "right")) { return "右"; }
    if (0 == strcmp(value, "rightMax")) { return "最右"; }
    if (0 == strcmp(value, "wide")) { return "广角"; }
    return value;
}

const char *ac_swingh_mode(const char *value)
{
    if (0 == strcmp(value, "关闭")) { return "off"; }
    if (0 == strcmp(value, "自动")) { return "auto"; }
    if (0 == strcmp(value, "最左")) { return "leftMax"; }
    if (0 == strcmp(value, "左")) { return "left"; }
    if (0 == strcmp(value, "中间")) { return "middle"; }
    if (0 == strcmp(value, "右")) { return "right"; }
    if (0 == strcmp(value, "最右")) { return "rightMax"; }
    if (0 == strcmp(value, "广角")) { return "wide"; }
    return value;
}

bool publish_string(EspAtTransport &transport, const char *topic, const char *payload, bool retain)
{
    if (g_static_discovery_scan)
    {
        const uint16_t visit = g_static_discovery_visit++;
        if (visit != g_static_discovery_target)
        {
            return true;
        }
        g_static_discovery_target_seen = true;
    }

    const bool published = transport.mqtt_publish(topic, (NULL == payload) ? "" : payload, retain);
    if (g_track_publish_result && !published)
    {
        g_publish_result = false;
    }
    return published;
}

bool publish_bool_state(EspAtTransport &transport, const char *topic, bool value)
{
    return publish_string(transport, topic, on_off(value), true);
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

void append_json_field(char *out, size_t out_size, const char *key, const char *value)
{
    if ((NULL == out) || (0U == out_size) || (NULL == key) || (NULL == value) || ('\0' == value[0]))
    {
        return;
    }

    char escaped[96];
    app_json_escape(value, escaped, sizeof(escaped));
    const size_t len = strlen(out);
    if (len >= out_size)
    {
        return;
    }
    snprintf(out + len, out_size - len, ",\"%s\":\"%s\"", key, escaped);
}

void make_entity_fields(char *out,
                        size_t out_size,
                        const char *icon,
                        const char *entity_category,
                        const char *device_class)
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    out[0] = '\0';
    append_json_field(out, out_size, "icon", icon);
    append_json_field(out, out_size, "entity_category", entity_category);
    append_json_field(out, out_size, "device_class", device_class);
}

void make_entity_name(char *out, size_t out_size, const char *suffix)
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    if ((NULL == suffix) || ('\0' == suffix[0]))
    {
        snprintf(out, out_size, "%s", APP_HA_AC1_NAME);
        return;
    }

    snprintf(out, out_size, "%s_%s", APP_HA_AC1_NAME, suffix);
}

void publish_switch_discovery(EspAtTransport &transport,
                              const char *object_id,
                              const char *name,
                              const char *command_topic,
                              const char *state_topic,
                              const char *availability_topic,
                              const char *icon,
                              const char *entity_category,
                              const char *device_json)
{
    char entity_fields[180];
    make_entity_fields(entity_fields, sizeof(entity_fields), icon, entity_category, NULL);
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/switch/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"default_entity_id\":\"switch.%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"state_topic\":\"%s\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\"%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             g_ha_scratch.state_escaped,
             entity_fields,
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
                              const char *icon,
                              const char *device_json)
{
    char entity_fields[180];
    make_entity_fields(entity_fields, sizeof(entity_fields), icon, NULL, NULL);
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/select/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"default_entity_id\":\"select.%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"state_topic\":\"%s\",\"options\":%s%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             g_ha_scratch.state_escaped,
             options_json,
             entity_fields,
             device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
}

void publish_button_discovery(EspAtTransport &transport,
                              const char *object_id,
                              const char *name,
                              const char *command_topic,
                              const char *availability_topic,
                              const char *icon,
                              const char *entity_category,
                              const char *device_json)
{
    char entity_fields[180];
    make_entity_fields(entity_fields, sizeof(entity_fields), icon, entity_category, NULL);
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/button/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"default_entity_id\":\"button.%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"payload_press\":\"PRESS\"%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             entity_fields,
             device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
}

void publish_text_discovery(EspAtTransport &transport,
                            const char *object_id,
                            const char *name,
                            const char *command_topic,
                            const char *state_topic,
                            const char *availability_topic,
                            const char *icon,
                            const char *device_json)
{
    char entity_fields[180];
    make_entity_fields(entity_fields, sizeof(entity_fields), icon, NULL, NULL);
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(command_topic, g_ha_scratch.command_escaped, sizeof(g_ha_scratch.command_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/text/%s/config", APP_HA_DISCOVERY_PREFIX, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"default_entity_id\":\"text.%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"command_topic\":\"%s\","
             "\"state_topic\":\"%s\",\"mode\":\"text\",\"max\":23%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.command_escaped,
             g_ha_scratch.state_escaped,
             entity_fields,
             device_json);
    publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
}

void remove_discovery(EspAtTransport &transport, const char *component, const char *object_id)
{
    snprintf(g_ha_scratch.topic,
             sizeof(g_ha_scratch.topic),
             "%s/%s/%s/config",
             APP_HA_DISCOVERY_PREFIX,
             component,
             object_id);
    publish_string(transport, g_ha_scratch.topic, "", true);
}

void publish_sensor_discovery(EspAtTransport &transport,
                              const char *component,
                              const char *object_id,
                              const char *name,
                              const char *state_topic,
                              const char *availability_topic,
                              const char *icon,
                              const char *entity_category,
                              const char *device_class,
                              const char *device_json)
{
    char entity_fields[180];
    make_entity_fields(entity_fields, sizeof(entity_fields), icon, entity_category, device_class);
    app_json_escape(name, g_ha_scratch.name_escaped, sizeof(g_ha_scratch.name_escaped));
    app_json_escape(object_id, g_ha_scratch.object_escaped, sizeof(g_ha_scratch.object_escaped));
    app_json_escape(state_topic, g_ha_scratch.state_escaped, sizeof(g_ha_scratch.state_escaped));
    app_json_escape(availability_topic, g_ha_scratch.availability_escaped, sizeof(g_ha_scratch.availability_escaped));
    snprintf(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "%s/%s/%s/config", APP_HA_DISCOVERY_PREFIX, component, object_id);
    snprintf(g_ha_scratch.payload,
             sizeof(g_ha_scratch.payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"object_id\":\"%s\","
             "\"default_entity_id\":\"%s.%s\","
             "\"availability_topic\":\"%s\",\"payload_available\":\"online\","
             "\"payload_not_available\":\"offline\",\"state_topic\":\"%s\"%s,%s}",
             g_ha_scratch.name_escaped,
             g_ha_scratch.object_escaped,
             g_ha_scratch.object_escaped,
             component,
             g_ha_scratch.object_escaped,
             g_ha_scratch.availability_escaped,
             g_ha_scratch.state_escaped,
             entity_fields,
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
    next_subscription_attempt_ms_(0U),
    last_mqtt_status_version_(0U),
    ac_command_count_(0U),
    ac_command_success_count_(0U),
    ac_command_error_count_(0U),
    pending_discovery_index_(0U),
    pending_ac_status_(),
    pending_ac_state_json_(),
    pending_wifi_ip_(),
    pending_mqtt_connected_(false),
    pending_ac_state_due_ms_(0U),
    pending_ac_state_index_(0U),
    pending_ac_state_dirty_(),
    pending_ac_state_(false),
    ac_state_initialized_(false),
    pending_slot_active_(0U),
    pending_slot_count_(0U),
    pending_slot_learning_(false),
    pending_slot_valid_(),
    pending_slot_protocols_(),
    pending_slot_state_index_(0U),
    pending_slot_state_dirty_(),
    pending_slot_state_(false),
    slot_state_initialized_(false),
    pending_generic_status_(),
    pending_generic_state_index_(0U),
    pending_generic_state_dirty_(),
    pending_generic_discovery_index_(0U),
    pending_generic_discovery_dirty_(),
    pending_generic_state_(false),
    pending_generic_discovery_(false),
    generic_state_initialized_(false),
    generic_discovery_initialized_(false),
    next_publish_lane_(0U)
{
}

void HomeAssistantBridge::begin(EspAtTransport &transport)
{
    if (!should_enable())
    {
        return;
    }

    (void) transport;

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
        next_subscription_attempt_ms_ = 0U;
        if (!transport.mqtt_connected())
        {
            mqtt_configured_ = false;
            discovery_published_ = false;
            subscriptions_ready_ = false;
            profile_restored_ = false;
            pending_discovery_index_ = 0U;
            pending_ac_state_ = false;
            pending_slot_state_ = false;
            pending_generic_state_ = false;
            pending_generic_discovery_ = false;
            ac_state_initialized_ = false;
            slot_state_initialized_ = false;
            generic_state_initialized_ = false;
            generic_discovery_initialized_ = false;
            memset(pending_ac_state_dirty_, 0, sizeof(pending_ac_state_dirty_));
            memset(pending_slot_state_dirty_, 0, sizeof(pending_slot_state_dirty_));
            memset(pending_generic_state_dirty_, 0, sizeof(pending_generic_state_dirty_));
            memset(pending_generic_discovery_dirty_, 0, sizeof(pending_generic_discovery_dirty_));
            next_mqtt_connect_ms_ = millis() + kMqttReconnectDelayMs;
        }
    }

    ensure_mqtt(transport);

    if (!transport.mqtt_connected())
    {
        return;
    }

    const uint32_t now = millis();
    if (!subscriptions_ready_ &&
        (0U == next_subscription_attempt_ms_ ||
         static_cast<int32_t>(now - next_subscription_attempt_ms_) >= 0))
    {
        subscribe_commands(transport);
        if (!subscriptions_ready_)
        {
            next_subscription_attempt_ms_ = now + kSubscriptionRetryDelayMs;
        }
    }

    // Incoming MQTT control always wins over retained-state or Discovery work.
    // This keeps a reconnect or a large generic-device snapshot from delaying
    // an actual remote-control operation.
    if (transport.has_pending_packet())
    {
        return;
    }

    if (!discovery_published_)
    {
        publish_discovery(transport);
        if (!discovery_published_)
        {
            return;
        }
        publish_state(transport, ir);
    }

    for (uint8_t lane_offset = 0U; lane_offset < kPublishLaneCount; lane_offset++)
    {
        const uint8_t lane = static_cast<uint8_t>((next_publish_lane_ + lane_offset) % kPublishLaneCount);
        bool attempted = false;
        switch (lane)
        {
            case 0U:
                attempted = publish_next_ac_state(transport);
                break;
            case 1U:
                attempted = publish_next_slot_state(transport);
                break;
            case 2U:
                attempted = publish_next_generic_state(transport);
                break;
            case 3U:
                attempted = publish_next_generic_discovery(transport);
                break;
            default:
                break;
        }
        if (attempted)
        {
            next_publish_lane_ = static_cast<uint8_t>((lane + 1U) % kPublishLaneCount);
            return;
        }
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

    AirconStatus next_status;
    ir.status(&next_status);
    ir.state_json(g_ha_scratch.state_json, sizeof(g_ha_scratch.state_json), "state");
    trim_line(g_ha_scratch.state_json);

    TransportStatus network_status;
    transport.status(&network_status);
    const char *next_wifi_ip = ('\0' == network_status.station_ip[0]) ?
                               "unknown" : network_status.station_ip;

    if (!ac_state_initialized_)
    {
        memset(pending_ac_state_dirty_, 1, sizeof(pending_ac_state_dirty_));
    }
    else
    {
        if (pending_ac_status_.learning != next_status.learning)
        {
            pending_ac_state_dirty_[0U] = true;
        }
        if (pending_ac_status_.valid != next_status.valid)
        {
            // Validity changes how HA should interpret every control state.
            for (uint8_t index = 1U; index <= 16U; index++)
            {
                pending_ac_state_dirty_[index] = true;
            }
        }
        if ((pending_ac_status_.power != next_status.power) ||
            (0 != strcmp(pending_ac_status_.mode, next_status.mode)))
        {
            pending_ac_state_dirty_[1U] = true;
        }
        if (pending_ac_status_.power != next_status.power)
        {
            pending_ac_state_dirty_[2U] = true;
        }
        const float degrees_delta = pending_ac_status_.degrees - next_status.degrees;
        if ((degrees_delta > 0.01f) || (degrees_delta < -0.01f))
        {
            pending_ac_state_dirty_[3U] = true;
        }
        if (0 != strcmp(pending_ac_status_.fanspeed, next_status.fanspeed))
        {
            pending_ac_state_dirty_[4U] = true;
        }
        if (0 != strcmp(pending_ac_status_.swingv, next_status.swingv))
        {
            pending_ac_state_dirty_[5U] = true;
        }
        if (0 != strcmp(pending_ac_status_.swingh, next_status.swingh))
        {
            pending_ac_state_dirty_[6U] = true;
        }
        const bool previous_bools[] = {pending_ac_status_.quiet, pending_ac_status_.turbo,
                                       pending_ac_status_.econo, pending_ac_status_.light,
                                       pending_ac_status_.filter, pending_ac_status_.clean,
                                       pending_ac_status_.beep, pending_ac_status_.ifeel};
        const bool next_bools[] = {next_status.quiet, next_status.turbo,
                                   next_status.econo, next_status.light,
                                   next_status.filter, next_status.clean,
                                   next_status.beep, next_status.ifeel};
        for (uint8_t i = 0U; i < 8U; i++)
        {
            if (previous_bools[i] != next_bools[i])
            {
                pending_ac_state_dirty_[7U + i] = true;
            }
        }
        if (0 != strcmp(pending_ac_status_.protocol, next_status.protocol))
        {
            pending_ac_state_dirty_[16U] = true;
        }
        if (0 != strcmp(pending_ac_status_.frame_protocol, next_status.frame_protocol))
        {
            pending_ac_state_dirty_[17U] = true;
        }
        if (0 != strcmp(pending_ac_state_json_, g_ha_scratch.state_json))
        {
            pending_ac_state_dirty_[18U] = true;
            pending_ac_state_dirty_[19U] = true;
        }
        if (0 != strcmp(pending_wifi_ip_, next_wifi_ip))
        {
            pending_ac_state_dirty_[20U] = true;
        }
        if (pending_mqtt_connected_ != network_status.mqtt_connected)
        {
            pending_ac_state_dirty_[21U] = true;
        }
    }

    pending_ac_status_ = next_status;
    snprintf(pending_ac_state_json_,
             sizeof(pending_ac_state_json_),
             "%s",
             g_ha_scratch.state_json);
    snprintf(pending_wifi_ip_, sizeof(pending_wifi_ip_), "%s", next_wifi_ip);
    pending_mqtt_connected_ = network_status.mqtt_connected;
    ac_state_initialized_ = true;
    pending_ac_state_due_ms_ = millis();
    pending_ac_state_index_ = 0U;
    pending_ac_state_ = false;
    for (uint8_t index = 0U; index < kAcStateTopicCount; index++)
    {
        pending_ac_state_ = pending_ac_state_ || pending_ac_state_dirty_[index];
    }
}

void HomeAssistantBridge::publish_ac_update(EspAtTransport &transport,
                                            const AirconIrService &ir,
                                            const char *command_json)
{
    if (!should_enable() || !transport.mqtt_connected() || (NULL == command_json))
    {
        return;
    }

    AirconStatus status;
    ir.status(&status);
    bool published = false;
    bool bool_value = false;
    float float_value = 0.0f;
    char string_value[32] = {};

    const bool has_power = app_json_get_bool(command_json, "power", &bool_value);
    const bool has_mode = app_json_get_string(command_json, "mode", string_value, sizeof(string_value));
    if (has_power || has_mode)
    {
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
        published = true;
    }

    if (app_json_get_float(command_json, "degrees", &float_value))
    {
        snprintf(g_ha_scratch.payload,
                 sizeof(g_ha_scratch.payload),
                 "%d",
                 static_cast<int>(status.degrees + 0.5f));
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/temperature/state");
        publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
        published = true;
    }
    if (app_json_get_string(command_json, "fanspeed", string_value, sizeof(string_value)))
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/fan/state");
        publish_string(transport, g_ha_scratch.topic, ha_fan_mode(status.fanspeed), true);
        published = true;
    }
    if (app_json_get_string(command_json, "swingv", string_value, sizeof(string_value)))
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingv/state");
        publish_string(transport, g_ha_scratch.topic, ha_swingv_mode(status.swingv), true);
        published = true;
    }
    if (app_json_get_string(command_json, "swingh", string_value, sizeof(string_value)))
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingh/state");
        publish_string(transport, g_ha_scratch.topic, ha_swingh_mode(status.swingh), true);
        published = true;
    }

    const char *const bool_fields[] = {"quiet", "turbo", "econo", "light", "filter", "clean", "beep", "ifeel"};
    const bool bool_states[] = {status.quiet, status.turbo, status.econo, status.light,
                                status.filter, status.clean, status.beep, status.ifeel};
    for (size_t i = 0U; i < (sizeof(bool_fields) / sizeof(bool_fields[0])); i++)
    {
        if (!app_json_get_bool(command_json, bool_fields[i], &bool_value))
        {
            continue;
        }

        char suffix[48];
        snprintf(suffix, sizeof(suffix), "ac/1/%s/state", bool_fields[i]);
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), suffix);
        publish_bool_state(transport, g_ha_scratch.topic, bool_states[i]);
        published = true;
    }

    // apply_state_json() has already completed exactly one IR transmission at
    // this point.  Only acknowledge the fields changed by this command here;
    // starting a full MQTT snapshot immediately after every IR command keeps
    // the transport continuously busy and can delay the next real control
    // operation.  The controller schedules the complete snapshot after its
    // short coalesced profile-save window.
    if (!published)
    {
        publish_state(transport, ir);
    }
    else
    {
        // Refresh any older queued snapshot immediately, but leave a short
        // quiet window before draining it.  The changed command topic above is
        // already current, and another HA/local operation can now transmit IR
        // without competing with a burst of background state publishes.
        publish_state(transport, ir);
        pending_ac_state_due_ms_ = millis() + kAcStateSettleDelayMs;
    }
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

void HomeAssistantBridge::publish_slot_state(EspAtTransport &transport,
                                             uint8_t active_slot,
                                             uint8_t slot_count,
                                             bool learning,
                                             const bool *slot_valid,
                                             const char slot_protocols[][24])
{
    if (!should_enable() || !transport.mqtt_connected())
    {
        return;
    }

    const uint8_t next_count = (slot_count <= APP_PROFILE_SLOT_COUNT) ?
                               slot_count : APP_PROFILE_SLOT_COUNT;
    const uint8_t next_active = (next_count > 0U && active_slot < next_count) ?
                                active_slot : 0U;
    if (!slot_state_initialized_)
    {
        memset(pending_slot_state_dirty_, 1, sizeof(pending_slot_state_dirty_));
    }
    else
    {
        if (pending_slot_active_ != next_active)
        {
            pending_slot_state_dirty_[0U] = true;
        }
        if (pending_slot_learning_ != learning)
        {
            pending_slot_state_dirty_[1U] = true;
        }
        if (pending_slot_count_ != next_count)
        {
            pending_slot_state_dirty_[2U] = true;
        }
    }

    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        const bool next_valid = (slot < next_count) &&
                                (NULL != slot_valid) && slot_valid[slot];
        const char *next_protocol = (slot < next_count && NULL != slot_protocols) ?
                                    slot_protocols[slot] : "";
        if (slot_state_initialized_ &&
            ((pending_slot_valid_[slot] != next_valid) ||
             (0 != strcmp(pending_slot_protocols_[slot], next_protocol))))
        {
            pending_slot_state_dirty_[kSlotStateFixedTopicCount + slot] = true;
        }
        pending_slot_valid_[slot] = next_valid;
        snprintf(pending_slot_protocols_[slot],
                 sizeof(pending_slot_protocols_[slot]),
                 "%s",
                 next_protocol);
    }

    pending_slot_count_ = next_count;
    pending_slot_active_ = next_active;
    pending_slot_learning_ = learning;
    slot_state_initialized_ = true;
    pending_slot_state_index_ = 0U;
    pending_slot_state_ = false;
    for (uint8_t index = 0U; index < kSlotStateTopicCount; index++)
    {
        pending_slot_state_ = pending_slot_state_ || pending_slot_state_dirty_[index];
    }
}

void HomeAssistantBridge::publish_generic_discovery(EspAtTransport &transport,
                                                    const GenericIrDeviceStatus &status)
{
    (void) transport;
    if (!generic_discovery_initialized_)
    {
        memset(pending_generic_discovery_dirty_,
               1,
               sizeof(pending_generic_discovery_dirty_));
        generic_discovery_initialized_ = true;
    }
    else
    {
        for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
        {
            if ((pending_generic_status_.command_valid[i] != status.command_valid[i]) ||
                (0 != strcmp(pending_generic_status_.command_names[i], status.command_names[i])))
            {
                pending_generic_discovery_dirty_[i * 2U] = true;
                pending_generic_discovery_dirty_[(i * 2U) + 1U] = true;
            }
        }
    }

    pending_generic_discovery_index_ = 0U;
    pending_generic_discovery_ = false;
    for (uint8_t index = 0U; index < kGenericDiscoveryTopicCount; index++)
    {
        pending_generic_discovery_ = pending_generic_discovery_ ||
                                     pending_generic_discovery_dirty_[index];
    }
}

bool HomeAssistantBridge::publish_generic_state(EspAtTransport &transport,
                                                const GenericIrDeviceStatus &status)
{
    if (!should_enable() || !transport.mqtt_connected())
    {
        return false;
    }

    publish_generic_discovery(transport, status);
    if (!generic_state_initialized_)
    {
        memset(pending_generic_state_dirty_, 1, sizeof(pending_generic_state_dirty_));
    }
    else
    {
        if (0 != strcmp(pending_generic_status_.last_key, status.last_key))
        {
            pending_generic_state_dirty_[0U] = true;
        }
        if ((pending_generic_status_.learning != status.learning) ||
            (0 != strcmp(pending_generic_status_.learning_key, status.learning_key)))
        {
            pending_generic_state_dirty_[1U] = true;
        }
        if (0 != strcmp(pending_generic_status_.type_label, status.type_label))
        {
            pending_generic_state_dirty_[2U] = true;
            pending_generic_state_dirty_[3U] = true;
        }
        if (0 != strcmp(pending_generic_status_.device_name, status.device_name))
        {
            pending_generic_state_dirty_[3U] = true;
        }
        if (pending_generic_status_.learned_count != status.learned_count)
        {
            pending_generic_state_dirty_[4U] = true;
        }

        for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
        {
            const uint16_t first_button_topic = static_cast<uint16_t>(
                kGenericStateFixedTopicCount + (i * 3U));
            if (pending_generic_status_.command_valid[i] != status.command_valid[i])
            {
                pending_generic_state_dirty_[4U] = true;
                pending_generic_state_dirty_[5U] = true;
                pending_generic_state_dirty_[first_button_topic] = true;
                pending_generic_state_dirty_[first_button_topic + 1U] = true;
                pending_generic_state_dirty_[first_button_topic + 2U] = true;
            }
            if (0 != strcmp(pending_generic_status_.command_names[i], status.command_names[i]))
            {
                // Button names are also used to render the learned list and the
                // human-readable learning/last-action states.
                pending_generic_state_dirty_[0U] = true;
                pending_generic_state_dirty_[1U] = true;
                pending_generic_state_dirty_[5U] = true;
                pending_generic_state_dirty_[first_button_topic + 2U] = true;
            }
            if (0 != strcmp(pending_generic_status_.command_protocols[i],
                            status.command_protocols[i]))
            {
                pending_generic_state_dirty_[first_button_topic + 1U] = true;
            }
        }
    }

    memcpy(&pending_generic_status_, &status, sizeof(pending_generic_status_));
    generic_state_initialized_ = true;
    pending_generic_state_index_ = 0U;
    pending_generic_state_ = false;
    for (uint16_t index = 0U; index < kGenericStateTopicCount; index++)
    {
        pending_generic_state_ = pending_generic_state_ ||
                                 pending_generic_state_dirty_[index];
    }
    return true;
}

bool HomeAssistantBridge::publish_next_ac_state(EspAtTransport &transport)
{
    if (!pending_ac_state_ || !transport.mqtt_connected())
    {
        return false;
    }
    if (static_cast<int32_t>(millis() - pending_ac_state_due_ms_) < 0)
    {
        return false;
    }

    while ((pending_ac_state_index_ < kAcStateTopicCount) &&
           !pending_ac_state_dirty_[pending_ac_state_index_])
    {
        pending_ac_state_index_++;
    }
    if (pending_ac_state_index_ >= kAcStateTopicCount)
    {
        pending_ac_state_ = false;
        return false;
    }

    const uint8_t index = pending_ac_state_index_;
    bool published = false;
    if (0U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "learn/state");
        published = publish_bool_state(transport, g_ha_scratch.topic, pending_ac_status_.learning);
    }
    else if (1U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/mode/state");
        const char *mode = pending_ac_status_.mode;
        if (!pending_ac_status_.valid || !pending_ac_status_.power || (0 == strcmp(mode, "off")))
        {
            mode = "off";
        }
        else if (0 == strcmp(mode, "fan"))
        {
            mode = "fan_only";
        }
        published = publish_string(transport, g_ha_scratch.topic, mode, true);
    }
    else if (2U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/power/state");
        published = publish_bool_state(transport,
                                       g_ha_scratch.topic,
                                       pending_ac_status_.valid && pending_ac_status_.power);
    }
    else if (3U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/temperature/state");
        snprintf(g_ha_scratch.payload,
                 sizeof(g_ha_scratch.payload),
                 "%d",
                 static_cast<int>(pending_ac_status_.degrees + 0.5f));
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else if (4U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/fan/state");
        published = publish_string(transport,
                                   g_ha_scratch.topic,
                                   ha_fan_mode(pending_ac_status_.fanspeed),
                                   true);
    }
    else if (5U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingv/state");
        published = publish_string(transport,
                                   g_ha_scratch.topic,
                                   ha_swingv_mode(pending_ac_status_.swingv),
                                   true);
    }
    else if (6U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/swingh/state");
        published = publish_string(transport,
                                   g_ha_scratch.topic,
                                   ha_swingh_mode(pending_ac_status_.swingh),
                                   true);
    }
    else if ((index >= 7U) && (index < 15U))
    {
        const uint8_t bool_index = static_cast<uint8_t>(index - 7U);
        const bool bool_states[] = {pending_ac_status_.quiet, pending_ac_status_.turbo,
                                    pending_ac_status_.econo, pending_ac_status_.light,
                                    pending_ac_status_.filter, pending_ac_status_.clean,
                                    pending_ac_status_.beep, pending_ac_status_.ifeel};
        char suffix[48];
        snprintf(suffix, sizeof(suffix), "ac/1/%s/state", kBoolFields[bool_index]);
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), suffix);
        published = publish_bool_state(transport, g_ha_scratch.topic, bool_states[bool_index]);
    }
    else if (15U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/profile_valid/state");
        published = publish_bool_state(transport, g_ha_scratch.topic, pending_ac_status_.valid);
    }
    else if (16U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/protocol/state");
        published = publish_string(transport, g_ha_scratch.topic, pending_ac_status_.protocol, true);
    }
    else if (17U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/last_frame/state");
        published = publish_string(transport, g_ha_scratch.topic, pending_ac_status_.frame_protocol, true);
    }
    else if (18U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/state");
        published = publish_string(transport, g_ha_scratch.topic, pending_ac_state_json_, true);
    }
    else if (19U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "ac/1/attributes");
        published = publish_string(transport, g_ha_scratch.topic, pending_ac_state_json_, true);
    }
    else if (20U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "network/wifi_ip/state");
        published = publish_string(transport, g_ha_scratch.topic, pending_wifi_ip_, true);
    }
    else if (21U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "network/mqtt/state");
        published = publish_bool_state(transport, g_ha_scratch.topic, pending_mqtt_connected_);
    }
    else
    {
        pending_ac_state_ = false;
        return false;
    }

    if (published)
    {
        pending_ac_state_dirty_[index] = false;
        pending_ac_state_index_++;
        if (pending_ac_state_index_ >= kAcStateTopicCount)
        {
            pending_ac_state_ = false;
        }
    }
    return true;
}

bool HomeAssistantBridge::publish_next_slot_state(EspAtTransport &transport)
{
    if (!pending_slot_state_ || !transport.mqtt_connected())
    {
        return false;
    }

    while ((pending_slot_state_index_ < kSlotStateTopicCount) &&
           !pending_slot_state_dirty_[pending_slot_state_index_])
    {
        pending_slot_state_index_++;
    }
    if (pending_slot_state_index_ >= kSlotStateTopicCount)
    {
        pending_slot_state_ = false;
        return false;
    }

    const uint8_t index = pending_slot_state_index_;
    bool published = false;
    if (0U == index)
    {
        snprintf(g_ha_scratch.payload,
                 sizeof(g_ha_scratch.payload),
                 "槽位%u",
                 static_cast<unsigned int>(pending_slot_active_ + 1U));
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "profile/active_slot/state");
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else if (1U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "profile/slot_learning/state");
        published = publish_bool_state(transport, g_ha_scratch.topic, pending_slot_learning_);
    }
    else if (2U == index)
    {
        snprintf(g_ha_scratch.payload,
                 sizeof(g_ha_scratch.payload),
                 "%u",
                 static_cast<unsigned int>(pending_slot_count_));
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "profile/slot_count/state");
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else
    {
        const uint8_t slot = static_cast<uint8_t>(index - kSlotStateFixedTopicCount);
        snprintf(g_ha_scratch.topic,
                 sizeof(g_ha_scratch.topic),
                 "%s/profile/slot/%u/protocol/state",
                 APP_MQTT_BASE_TOPIC,
                 static_cast<unsigned int>(slot + 1U));
        const char *protocol = (pending_slot_valid_[slot] &&
                                ('\0' != pending_slot_protocols_[slot][0])) ?
                               pending_slot_protocols_[slot] : "未学习";
        published = publish_string(transport, g_ha_scratch.topic, protocol, true);
    }

    if (published)
    {
        pending_slot_state_dirty_[index] = false;
        pending_slot_state_index_++;
        if (pending_slot_state_index_ >= kSlotStateTopicCount)
        {
            pending_slot_state_ = false;
        }
    }
    return true;
}

bool HomeAssistantBridge::publish_next_generic_state(EspAtTransport &transport)
{
    if (!pending_generic_state_ || !transport.mqtt_connected())
    {
        return false;
    }

    while ((pending_generic_state_index_ < kGenericStateTopicCount) &&
           !pending_generic_state_dirty_[pending_generic_state_index_])
    {
        pending_generic_state_index_++;
    }
    if (pending_generic_state_index_ >= kGenericStateTopicCount)
    {
        pending_generic_state_ = false;
        return false;
    }

    const uint16_t index = pending_generic_state_index_;
    bool published = false;
    if (0U == index)
    {
        const char *label = "无";
        GenericIrCommand command;
        if (GenericIrDeviceService::parse_command(pending_generic_status_.last_key, &command))
        {
            const uint8_t command_index = static_cast<uint8_t>(command);
            label = ('\0' != pending_generic_status_.command_names[command_index][0]) ?
                    pending_generic_status_.command_names[command_index] :
                    GenericIrDeviceService::command_label(command);
        }
        else if ('\0' != pending_generic_status_.last_key[0])
        {
            label = pending_generic_status_.last_key;
        }
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/last_action/state");
        published = publish_string(transport, g_ha_scratch.topic, label, true);
    }
    else if (1U == index)
    {
        if (pending_generic_status_.learning && ('\0' != pending_generic_status_.learning_key[0]))
        {
            GenericIrCommand command;
            const char *label = pending_generic_status_.learning_key;
            if (GenericIrDeviceService::parse_command(pending_generic_status_.learning_key, &command))
            {
                const uint8_t command_index = static_cast<uint8_t>(command);
                label = ('\0' != pending_generic_status_.command_names[command_index][0]) ?
                        pending_generic_status_.command_names[command_index] :
                        GenericIrDeviceService::command_label(command);
            }
            snprintf(g_ha_scratch.payload, sizeof(g_ha_scratch.payload), "正在学习%s", label);
        }
        else
        {
            snprintf(g_ha_scratch.payload, sizeof(g_ha_scratch.payload), "%s", "空闲");
        }
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/learning/state");
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else if (2U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/type/state");
        published = publish_string(transport,
                                   g_ha_scratch.topic,
                                   ('\0' != pending_generic_status_.type_label[0]) ?
                                   pending_generic_status_.type_label : "其他",
                                   true);
    }
    else if (3U == index)
    {
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/name/state");
        published = publish_string(transport,
                                   g_ha_scratch.topic,
                                   ('\0' != pending_generic_status_.device_name[0]) ?
                                   pending_generic_status_.device_name :
                                   pending_generic_status_.type_label,
                                   true);
    }
    else if (4U == index)
    {
        snprintf(g_ha_scratch.payload,
                 sizeof(g_ha_scratch.payload),
                 "%u",
                 static_cast<unsigned int>(pending_generic_status_.learned_count));
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/learned_count/state");
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else if (5U == index)
    {
        g_ha_scratch.payload[0] = '\0';
        for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
        {
            if (!pending_generic_status_.command_valid[i])
            {
                continue;
            }
            if ('\0' != g_ha_scratch.payload[0])
            {
                strncat(g_ha_scratch.payload,
                        "、",
                        sizeof(g_ha_scratch.payload) - strlen(g_ha_scratch.payload) - 1U);
            }
            strncat(g_ha_scratch.payload,
                    ('\0' != pending_generic_status_.command_names[i][0]) ?
                    pending_generic_status_.command_names[i] :
                    GenericIrDeviceService::command_label(static_cast<GenericIrCommand>(i)),
                    sizeof(g_ha_scratch.payload) - strlen(g_ha_scratch.payload) - 1U);
        }
        if ('\0' == g_ha_scratch.payload[0])
        {
            snprintf(g_ha_scratch.payload, sizeof(g_ha_scratch.payload), "%s", "未学习");
        }
        make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "device/learned/state");
        published = publish_string(transport, g_ha_scratch.topic, g_ha_scratch.payload, true);
    }
    else
    {
        const uint16_t button_topic_index = index - kGenericStateFixedTopicCount;
        const uint8_t command_index = static_cast<uint8_t>(button_topic_index / 3U);
        const uint8_t field_index = static_cast<uint8_t>(button_topic_index % 3U);
        if (command_index >= APP_GENERIC_IR_COMMAND_COUNT)
        {
            pending_generic_state_ = false;
            return false;
        }

        char suffix[80];
        if (0U == field_index)
        {
            snprintf(suffix,
                     sizeof(suffix),
                     "device/button/%u/learned",
                     static_cast<unsigned int>(command_index + 1U));
            make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), suffix);
            published = publish_bool_state(transport,
                                           g_ha_scratch.topic,
                                           pending_generic_status_.command_valid[command_index]);
        }
        else if (1U == field_index)
        {
            snprintf(suffix,
                     sizeof(suffix),
                     "device/button/%u/protocol",
                     static_cast<unsigned int>(command_index + 1U));
            make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), suffix);
            published = publish_string(transport,
                                       g_ha_scratch.topic,
                                       pending_generic_status_.command_valid[command_index] ?
                                       (('\0' != pending_generic_status_.command_protocols[command_index][0]) ?
                                        pending_generic_status_.command_protocols[command_index] : "RAW") :
                                       "未学习",
                                       true);
        }
        else
        {
            snprintf(suffix,
                     sizeof(suffix),
                     "device/button/%u/name/state",
                     static_cast<unsigned int>(command_index + 1U));
            make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), suffix);
            published = publish_string(transport,
                                       g_ha_scratch.topic,
                                       pending_generic_status_.command_valid[command_index] ?
                                       pending_generic_status_.command_names[command_index] : "",
                                       true);
        }
    }

    if (published)
    {
        pending_generic_state_dirty_[index] = false;
        pending_generic_state_index_++;
        if (pending_generic_state_index_ >= kGenericStateTopicCount)
        {
            pending_generic_state_ = false;
        }
    }
    return true;
}

bool HomeAssistantBridge::publish_next_generic_discovery(EspAtTransport &transport)
{
    if (!pending_generic_discovery_ || !transport.mqtt_connected())
    {
        return false;
    }

    while ((pending_generic_discovery_index_ < kGenericDiscoveryTopicCount) &&
           !pending_generic_discovery_dirty_[pending_generic_discovery_index_])
    {
        pending_generic_discovery_index_++;
    }
    if (pending_generic_discovery_index_ >= kGenericDiscoveryTopicCount)
    {
        pending_generic_discovery_ = false;
        return false;
    }

    const uint8_t command_index = static_cast<uint8_t>(pending_generic_discovery_index_ / 2U);
    const bool name_entity = 0U != (pending_generic_discovery_index_ % 2U);
    const bool valid = pending_generic_status_.command_valid[command_index];
    const char *button_name = ('\0' != pending_generic_status_.command_names[command_index][0]) ?
                              pending_generic_status_.command_names[command_index] :
                              GenericIrDeviceService::command_label(static_cast<GenericIrCommand>(command_index));

    make_device_json(g_ha_scratch.device_json, sizeof(g_ha_scratch.device_json));
    make_topic(g_ha_scratch.availability_topic, sizeof(g_ha_scratch.availability_topic), "status");
    g_publish_result = true;
    g_track_publish_result = true;
    if (!name_entity)
    {
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_device_button_%u",
                 APP_HA_AC1_OBJECT_ID,
                 static_cast<unsigned int>(command_index + 1U));
        if (valid)
        {
            snprintf(g_ha_scratch.command_topic,
                     sizeof(g_ha_scratch.command_topic),
                     "%s/device/button/%u/send",
                     APP_MQTT_BASE_TOPIC,
                     static_cast<unsigned int>(command_index + 1U));
            publish_button_discovery(transport,
                                     g_ha_scratch.object_id,
                                     button_name,
                                     g_ha_scratch.command_topic,
                                     g_ha_scratch.availability_topic,
                                     "mdi:remote",
                                     NULL,
                                     g_ha_scratch.device_json);
        }
        else
        {
            remove_discovery(transport, "button", g_ha_scratch.object_id);
        }
    }
    else
    {
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_device_button_%u_name",
                 APP_HA_AC1_OBJECT_ID,
                 static_cast<unsigned int>(command_index + 1U));
        if (valid)
        {
            snprintf(g_ha_scratch.name, sizeof(g_ha_scratch.name), "%s 名称", button_name);
            snprintf(g_ha_scratch.command_topic,
                     sizeof(g_ha_scratch.command_topic),
                     "%s/device/button/%u/name/set",
                     APP_MQTT_BASE_TOPIC,
                     static_cast<unsigned int>(command_index + 1U));
            snprintf(g_ha_scratch.state_topic,
                     sizeof(g_ha_scratch.state_topic),
                     "%s/device/button/%u/name/state",
                     APP_MQTT_BASE_TOPIC,
                     static_cast<unsigned int>(command_index + 1U));
            publish_text_discovery(transport,
                                   g_ha_scratch.object_id,
                                   g_ha_scratch.name,
                                   g_ha_scratch.command_topic,
                                   g_ha_scratch.state_topic,
                                   g_ha_scratch.availability_topic,
                                   "mdi:form-textbox",
                                   g_ha_scratch.device_json);
        }
        else
        {
            remove_discovery(transport, "text", g_ha_scratch.object_id);
        }
    }
    g_track_publish_result = false;

    if (g_publish_result)
    {
        pending_generic_discovery_dirty_[pending_generic_discovery_index_] = false;
        pending_generic_discovery_index_++;
        if (pending_generic_discovery_index_ >= kGenericDiscoveryTopicCount)
        {
            pending_generic_discovery_ = false;
        }
    }
    return true;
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
    out->ac_command_count = ac_command_count_;
    out->ac_command_success_count = ac_command_success_count_;
    out->ac_command_error_count = ac_command_error_count_;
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
    if (('\0' == status.station_ip[0]) || (0 == strcmp(status.station_ip, "0.0.0.0")))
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
    // Discovery contains more than one hundred retained MQTT writes.  Walk the
    // existing declaration once per poll but allow only the requested entry to
    // reach the transport, so UI and control packets get a scheduling point
    // between every publish without duplicating the configuration definitions.
    g_static_discovery_scan = true;
    g_static_discovery_target = pending_discovery_index_;
    g_static_discovery_visit = 0U;
    g_static_discovery_target_seen = false;
    g_publish_result = true;
    g_track_publish_result = true;
    publish_availability(transport, true);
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
             "\"default_entity_id\":\"climate.%s\","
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
             "\"fan_modes\":[\"自动\",\"最小\",\"低\",\"中\",\"中高\",\"高\",\"最大\"],"
             "\"swing_mode_command_topic\":\"%s/ac/1/swingv/set\","
             "\"swing_mode_state_topic\":\"%s/ac/1/swingv/state\","
             "\"swing_modes\":[\"关闭\",\"自动\",\"最高\",\"偏高\",\"中上\",\"中间\",\"偏低\",\"最低\"],"
             "\"power_command_topic\":\"%s/ac/1/power/set\","
             "\"power_state_topic\":\"%s/ac/1/power/state\","
             "\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
             "\"json_attributes_topic\":\"%s/ac/1/attributes\","
             "\"icon\":\"mdi:air-conditioner\",%s}",
             g_ha_scratch.name,
             g_ha_scratch.object_id,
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
        make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), kBoolFields[i]);
        publish_switch_discovery(transport,
                                 g_ha_scratch.object_id,
                                 g_ha_scratch.name,
                                 g_ha_scratch.command_topic,
                                 g_ha_scratch.state_topic,
                                 g_ha_scratch.availability_topic,
                                 kBoolIcons[i],
                                 NULL,
                                 g_ha_scratch.device_json);
    }

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/learn/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/learn/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_learn", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "learn");
    publish_switch_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote",
                             "config",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/profile/active_slot/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/profile/active_slot/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_active_slot", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "active_slot");
    char slot_options[384];
    size_t slot_options_offset = 0U;
    slot_options[slot_options_offset++] = '[';
    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        const int written = snprintf(slot_options + slot_options_offset,
                                     sizeof(slot_options) - slot_options_offset,
                                     "%s\"槽位%u\"",
                                     (0U == slot) ? "" : ",",
                                     static_cast<unsigned int>(slot + 1U));
        if ((written < 0) ||
            (static_cast<size_t>(written) >= (sizeof(slot_options) - slot_options_offset)))
        {
            slot_options_offset = 0U;
            break;
        }
        slot_options_offset += static_cast<size_t>(written);
    }
    if ((slot_options_offset + 2U) <= sizeof(slot_options))
    {
        slot_options[slot_options_offset++] = ']';
        slot_options[slot_options_offset] = '\0';
    }
    else
    {
        snprintf(slot_options, sizeof(slot_options), "[\"槽位1\"]");
    }
    publish_select_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             slot_options,
                             "mdi:database-marker",
                             g_ha_scratch.device_json);

    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        snprintf(g_ha_scratch.command_topic,
                 sizeof(g_ha_scratch.command_topic),
                 "%s/profile/slot/%u/learn/set",
                 APP_MQTT_BASE_TOPIC,
                 static_cast<unsigned int>(slot + 1U));
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_learn_slot_%u",
                 APP_HA_AC1_OBJECT_ID,
                 static_cast<unsigned int>(slot + 1U));
        snprintf(g_ha_scratch.name,
                 sizeof(g_ha_scratch.name),
                 "ac1_learn_slot_%u",
                 static_cast<unsigned int>(slot + 1U));
        publish_button_discovery(transport,
                                 g_ha_scratch.object_id,
                                 g_ha_scratch.name,
                                 g_ha_scratch.command_topic,
                                 g_ha_scratch.availability_topic,
                                 "mdi:database-import",
                                 "config",
                                 g_ha_scratch.device_json);
    }

    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        snprintf(g_ha_scratch.state_topic,
                 sizeof(g_ha_scratch.state_topic),
                 "%s/profile/slot/%u/protocol/state",
                 APP_MQTT_BASE_TOPIC,
                 static_cast<unsigned int>(slot + 1U));
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_slot_%u_protocol",
                 APP_HA_AC1_OBJECT_ID,
                 static_cast<unsigned int>(slot + 1U));
        snprintf(g_ha_scratch.name,
                 sizeof(g_ha_scratch.name),
                 "ac1_slot_%u_protocol",
                 static_cast<unsigned int>(slot + 1U));
        publish_sensor_discovery(transport,
                                 "sensor",
                                 g_ha_scratch.object_id,
                                 g_ha_scratch.name,
                                 g_ha_scratch.state_topic,
                                 g_ha_scratch.availability_topic,
                                 "mdi:database-search",
                                 "diagnostic",
                                 NULL,
                                 g_ha_scratch.device_json);
    }

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/ac/1/swingh/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/ac/1/swingh/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_swingh", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "swingh");
    publish_select_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "[\"关闭\",\"自动\",\"最左\",\"左\",\"中间\",\"右\",\"最右\",\"广角\"]",
                             "mdi:arrow-left-right",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/action/sync/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_sync", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "sync");
    publish_button_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:sync",
                             "config",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/action/wifi_reset/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_wifi_reset", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "wifi_reset");
    publish_button_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:wifi-sync",
                             "config",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic, sizeof(g_ha_scratch.command_topic), "%s/action/ble_reset/set", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_ble_reset", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "ble_reset");
    publish_button_discovery(transport,
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.command_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:bluetooth-connect",
                             "config",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/ac/1/profile_valid/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_profile_valid", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "profile_valid");
    publish_sensor_discovery(transport,
                             "binary_sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:database-check",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/ac/1/protocol/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_protocol", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "protocol");
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/ac/1/last_frame/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_last_frame", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "last_frame");
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote-tv",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/profile/slot_count/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_slot_count", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "slot_count");
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:database",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/profile/slot_learning/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_slot_learning", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "slot_learning");
    publish_sensor_discovery(transport,
                             "binary_sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:database-clock",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/network/wifi_ip/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_wifi_ip", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "wifi_ip");
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:ip-network",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic, sizeof(g_ha_scratch.state_topic), "%s/network/mqtt/state", APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id, sizeof(g_ha_scratch.object_id), "%s_mqtt_connected", APP_HA_AC1_OBJECT_ID);
    make_entity_name(g_ha_scratch.name, sizeof(g_ha_scratch.name), "mqtt_connected");
    publish_sensor_discovery(transport,
                             "binary_sensor",
                             g_ha_scratch.object_id,
                             g_ha_scratch.name,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             NULL,
                             "diagnostic",
                             "connectivity",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic,
             sizeof(g_ha_scratch.command_topic),
             "%s/device/type/set",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic,
             sizeof(g_ha_scratch.state_topic),
             "%s/device/type/state",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_type",
             APP_HA_AC1_OBJECT_ID);
    publish_select_discovery(transport,
                             g_ha_scratch.object_id,
                             "当前槽位设备类型",
                             g_ha_scratch.command_topic,
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "[\"空调\",\"电视\",\"机顶盒\",\"音响\",\"风扇\",\"其他\"]",
                             "mdi:remote-tv",
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic,
             sizeof(g_ha_scratch.command_topic),
             "%s/device/name/set",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.state_topic,
             sizeof(g_ha_scratch.state_topic),
             "%s/device/name/state",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_name",
             APP_HA_AC1_OBJECT_ID);
    publish_text_discovery(transport,
                           g_ha_scratch.object_id,
                           "设备名称",
                           g_ha_scratch.command_topic,
                           g_ha_scratch.state_topic,
                           g_ha_scratch.availability_topic,
                           "mdi:rename-box",
                           g_ha_scratch.device_json);

    snprintf(g_ha_scratch.command_topic,
             sizeof(g_ha_scratch.command_topic),
             "%s/device/button/learn_new",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_learn_new",
             APP_HA_AC1_OBJECT_ID);
    publish_button_discovery(transport,
                             g_ha_scratch.object_id,
                             "新增按键",
                             g_ha_scratch.command_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote-plus",
                             "config",
                             g_ha_scratch.device_json);

    // Remove retained Discovery entries from the previous fixed-button model.
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        const GenericIrCommand command = static_cast<GenericIrCommand>(i);
        const char *key = GenericIrDeviceService::command_key(command);
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_device_%s",
                 APP_HA_AC1_OBJECT_ID,
                 key);
        remove_discovery(transport, "button", g_ha_scratch.object_id);
        snprintf(g_ha_scratch.object_id,
                 sizeof(g_ha_scratch.object_id),
                 "%s_device_learn_%s",
                 APP_HA_AC1_OBJECT_ID,
                 key);
        remove_discovery(transport, "button", g_ha_scratch.object_id);
    }

    snprintf(g_ha_scratch.state_topic,
             sizeof(g_ha_scratch.state_topic),
             "%s/device/learned/state",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_learned",
             APP_HA_AC1_OBJECT_ID);
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             "通用设备已学习按键",
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic,
             sizeof(g_ha_scratch.state_topic),
             "%s/device/learning/state",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_learning",
             APP_HA_AC1_OBJECT_ID);
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             "通用设备学习状态",
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:progress-download",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    snprintf(g_ha_scratch.state_topic,
             sizeof(g_ha_scratch.state_topic),
             "%s/device/last_action/state",
             APP_MQTT_BASE_TOPIC);
    snprintf(g_ha_scratch.object_id,
             sizeof(g_ha_scratch.object_id),
             "%s_device_last_action",
             APP_HA_AC1_OBJECT_ID);
    publish_sensor_discovery(transport,
                             "sensor",
                             g_ha_scratch.object_id,
                             "通用设备最后操作",
                             g_ha_scratch.state_topic,
                             g_ha_scratch.availability_topic,
                             "mdi:remote",
                             "diagnostic",
                             NULL,
                             g_ha_scratch.device_json);

    g_track_publish_result = false;
    g_static_discovery_scan = false;
    if (!g_static_discovery_target_seen)
    {
        pending_discovery_index_ = 0U;
        discovery_published_ = true;
    }
    else if (g_publish_result)
    {
        pending_discovery_index_++;
    }
}

void HomeAssistantBridge::publish_availability(EspAtTransport &transport, bool online)
{
    char topic[160];
    make_topic(topic, sizeof(topic), "status");
    publish_string(transport, topic, online ? "online" : "offline", true);
}

void HomeAssistantBridge::publish_network_state(EspAtTransport &transport)
{
    if (!should_enable() || !transport.mqtt_connected())
    {
        return;
    }

    TransportStatus status;
    transport.status(&status);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "network/wifi_ip/state");
    publish_string(transport, g_ha_scratch.topic, ('\0' == status.station_ip[0]) ? "unknown" : status.station_ip, true);

    make_topic(g_ha_scratch.topic, sizeof(g_ha_scratch.topic), "network/mqtt/state");
    publish_bool_state(transport, g_ha_scratch.topic, status.mqtt_connected);
}

void HomeAssistantBridge::subscribe_commands(EspAtTransport &transport)
{
    char topic[160];
    make_topic(topic, sizeof(topic), "ac/1/+/set");
    const bool ac_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "learn/set");
    const bool learn_subscribed = transport.mqtt_subscribe(topic);
    // One three-level filter covers action/<name>/set,
    // profile/active_slot/set and device/<field>/set.  Keeping the total within
    // the ESP-AT per-link subscription limit prevents an endless resubscribe
    // loop when generic-device support is enabled.
    make_topic(topic, sizeof(topic), "+/+/set");
    const bool common_set_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "profile/slot/+/learn/set");
    const bool slot_learn_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "device/button/learn_new");
    const bool device_learn_new_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "device/button/+/name/set");
    const bool device_button_name_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "device/button/+/send");
    const bool device_button_send_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "device/command/+/send");
    const bool device_send_subscribed = transport.mqtt_subscribe(topic);
    make_topic(topic, sizeof(topic), "device/command/+/learn");
    const bool device_learn_subscribed = transport.mqtt_subscribe(topic);
    subscriptions_ready_ = ac_subscribed &&
                           learn_subscribed &&
                           common_set_subscribed &&
                           slot_learn_subscribed &&
                           device_learn_new_subscribed &&
                           device_button_name_subscribed &&
                           device_button_send_subscribed &&
                           device_send_subscribed &&
                           device_learn_subscribed;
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
    // TransportPacket accepts a 768-byte MQTT payload.  A complete ac/1/json/set
    // command can easily exceed the old 160-byte local copy when all options
    // are changed together, which silently truncated the tail and transmitted
    // only a partial state.  Reuse the bridge's single-threaded 900-byte scratch
    // buffer so parsing and the one IR send always see the complete command.
    char *const value = g_ha_scratch.state_json;
    snprintf(value,
             sizeof(g_ha_scratch.state_json),
             "%s",
             (NULL == payload) ? "" : payload);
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

    if (matches_topic(topic, "action/sync/set"))
    {
        publish_profile(transport, ir);
        publish_state(transport, ir);
        publish_ack(transport, "synced");
        return true;
    }

    if (matches_topic(topic, "action/wifi_reset/set"))
    {
        transport.reset_wifi();
        publish_ack(transport, "wifi_resetting");
        publish_network_state(transport);
        return true;
    }

    if (matches_topic(topic, "action/ble_reset/set"))
    {
        transport.reset_ble();
        publish_ack(transport, "ble_resetting");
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
        make_ac_json(command, sizeof(command), "fanspeed", ac_fan_mode(value), true);
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/swingv/set"))
    {
        make_ac_json(command, sizeof(command), "swingv", ac_swingv_mode(value), true);
        return apply_ac_json(command, transport, ir, profile_changed);
    }
    if (matches_topic(topic, "ac/1/swingh/set"))
    {
        make_ac_json(command, sizeof(command), "swingh", ac_swingh_mode(value), true);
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
    ac_command_count_++;
    char error[48];
    if (!ir.apply_state_json(json, error, sizeof(error)))
    {
        ac_command_error_count_++;
        publish_error(transport, error);
        publish_state(transport, ir);
        return true;
    }

    if (NULL != profile_changed)
    {
        *profile_changed = true;
    }
    ac_command_success_count_++;
    publish_ac_update(transport, ir, json);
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
