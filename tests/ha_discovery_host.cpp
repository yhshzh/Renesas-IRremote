#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/home_assistant_bridge.h"

namespace
{
const char *const kBaseTopic = "ra4m2_ir/84ffc3c2";

enum class AcStateField
{
    Power,
    Mode,
    Degrees,
    Fan,
    SwingV,
    SwingH,
    Quiet,
    Turbo,
    Econo,
    Light,
    Filter,
    Clean,
    Beep,
    IFeel,
};

size_t discovery_count(const EspAtTransport &transport)
{
    size_t count = 0U;
    for (const TestMqttMessage &message : transport.messages)
    {
        if (0U == message.topic.find("homeassistant/"))
        {
            count++;
        }
    }
    return count;
}

size_t configured_discovery_count(const EspAtTransport &transport)
{
    size_t count = 0U;
    for (const TestMqttMessage &message : transport.messages)
    {
        if ((0U == message.topic.find("homeassistant/")) && !message.payload.empty())
        {
            count++;
        }
    }
    return count;
}

void print_discovery(const EspAtTransport &transport)
{
    for (const TestMqttMessage &message : transport.messages)
    {
        if (0U == message.topic.find("homeassistant/"))
        {
            printf("%s\t%s\t%s\n",
                   message.payload.empty() ? "REMOVED" : "DISCOVERY",
                   message.topic.c_str(),
                   message.payload.c_str());
        }
    }
}

void poll_bridge(HomeAssistantBridge &bridge,
                 EspAtTransport &transport,
                 AirconIrService &ir,
                 size_t count)
{
    for (size_t i = 0U; i < count; i++)
    {
        bridge.poll(transport, ir);
    }
}

bool has_message(const EspAtTransport &transport, const char *suffix, const char *payload)
{
    char expected_topic[180];
    snprintf(expected_topic, sizeof(expected_topic), "%s/%s", kBaseTopic, suffix);
    for (const TestMqttMessage &message : transport.messages)
    {
        if ((message.topic == expected_topic) &&
            ((NULL == payload) || (message.payload == payload)))
        {
            return true;
        }
    }
    return false;
}

bool state_matches(const AirconStatus &status, AcStateField field, const char *expected)
{
    switch (field)
    {
        case AcStateField::Power: return status.power == (0 == strcmp(expected, "true"));
        case AcStateField::Mode: return 0 == strcmp(status.mode, expected);
        case AcStateField::Degrees: return fabsf(status.degrees - strtof(expected, NULL)) < 0.01f;
        case AcStateField::Fan: return 0 == strcmp(status.fanspeed, expected);
        case AcStateField::SwingV: return 0 == strcmp(status.swingv, expected);
        case AcStateField::SwingH: return 0 == strcmp(status.swingh, expected);
        case AcStateField::Quiet: return status.quiet == (0 == strcmp(expected, "true"));
        case AcStateField::Turbo: return status.turbo == (0 == strcmp(expected, "true"));
        case AcStateField::Econo: return status.econo == (0 == strcmp(expected, "true"));
        case AcStateField::Light: return status.light == (0 == strcmp(expected, "true"));
        case AcStateField::Filter: return status.filter == (0 == strcmp(expected, "true"));
        case AcStateField::Clean: return status.clean == (0 == strcmp(expected, "true"));
        case AcStateField::Beep: return status.beep == (0 == strcmp(expected, "true"));
        case AcStateField::IFeel: return status.ifeel == (0 == strcmp(expected, "true"));
        default: return false;
    }
}

void run_ac_case(HomeAssistantBridge &bridge,
                 EspAtTransport &transport,
                 AirconIrService &ir,
                 const char *name,
                 const char *command_suffix,
                 const char *command_payload,
                 const char *expected_state_suffix,
                 const char *expected_state_payload,
                 size_t expected_immediate_count,
                 AcStateField field,
                 const char *expected_state_value)
{
    transport.messages.clear();
    TransportPacket packet = {{TransportKind::Mqtt, 0}, {}, {}};
    snprintf(packet.topic, sizeof(packet.topic), "%s/%s", kBaseTopic, command_suffix);
    snprintf(packet.payload, sizeof(packet.payload), "%s", command_payload);
    const int apply_before = ir.apply_count;
    const int send_before = ir.ir_send_count;
    bool profile_changed = false;
    const bool handled = bridge.handle_packet(packet, transport, ir, &profile_changed);
    const int command_send_delta = ir.ir_send_count - send_before;
    const size_t immediate_count = transport.messages.size();
    AirconStatus status;
    ir.status(&status);
    const bool board_state_matches = state_matches(status, field, expected_state_value);

    // The deferred complete snapshot is MQTT-only.  Draining it must never
    // cause a second IR transmission for the same state command.
    poll_bridge(bridge, transport, ir, 650U);
    const bool feedback_found = has_message(transport,
                                            expected_state_suffix,
                                            expected_state_payload);
    const bool send_stable = (ir.ir_send_count == (send_before + 1));
    (void) expected_immediate_count;
    printf("AC_CASE\t%s\t%d\t%d\t%d\t%d\t%u\t%u\t%d\t%d\t%d\t%u\n",
           name,
           handled ? 1 : 0,
           profile_changed ? 1 : 0,
           ir.apply_count - apply_before,
           command_send_delta,
           0U,
           static_cast<unsigned int>(immediate_count),
           feedback_found ? 1 : 0,
           board_state_matches ? 1 : 0,
           send_stable ? 1 : 0,
           static_cast<unsigned int>(transport.messages.size()));
}
}

int main()
{
    AirconIrService ir;
    EspAtTransport transport;
    HomeAssistantBridge bridge;
    bridge.begin(transport);

    transport.pending_packet = true;
    bridge.poll(transport, ir);
    printf("DISCOVERY_PREEMPT\t%u\n", static_cast<unsigned int>(transport.messages.size()));
    transport.pending_packet = false;

    size_t discovery_poll_count = 0U;
    size_t max_messages_per_poll = 0U;
    HomeAssistantStatus status = {};
    while (discovery_poll_count < 400U)
    {
        const size_t before = transport.messages.size();
        bridge.poll(transport, ir);
        const size_t delta = transport.messages.size() - before;
        if (delta > max_messages_per_poll) { max_messages_per_poll = delta; }
        discovery_poll_count++;
        bridge.status(&status);
        if (status.discovery_published) { break; }
    }
    printf("DISCOVERY_SLICED\t%d\t%u\t%u\n",
           status.discovery_published ? 1 : 0,
           static_cast<unsigned int>(discovery_poll_count),
           static_cast<unsigned int>(max_messages_per_poll));

    GenericIrDeviceStatus generic = {};
    snprintf(generic.type, sizeof(generic.type), "%s", "tv");
    snprintf(generic.type_label, sizeof(generic.type_label), "%s", "电视");
    snprintf(generic.device_name, sizeof(generic.device_name), "%s", "客厅电视");
    generic.learned_count = 2U;
    generic.command_valid[0] = true;
    snprintf(generic.command_names[0], sizeof(generic.command_names[0]), "%s", "开关");
    snprintf(generic.command_protocols[0], sizeof(generic.command_protocols[0]), "%s", "NEC");
    generic.command_valid[2] = true;
    snprintf(generic.command_names[2], sizeof(generic.command_names[2]), "%s", "主页");
    snprintf(generic.command_protocols[2], sizeof(generic.command_protocols[2]), "%s", "RAW");
    const bool generic_published = bridge.publish_generic_state(transport, generic);
    poll_bridge(bridge, transport, ir, 500U);

    bridge.status(&status);
    printf("SUCCESS\t%d\t%d\t%d\t%u\t%u\t%u\n",
           status.discovery_published ? 1 : 0,
           generic_published ? 1 : 0,
           status.subscriptions_ready ? 1 : 0,
           static_cast<unsigned int>(discovery_count(transport)),
           static_cast<unsigned int>(configured_discovery_count(transport)),
           static_cast<unsigned int>(transport.subscriptions.size()));
    for (const std::string &subscription : transport.subscriptions)
    {
        printf("SUB\t%s\n", subscription.c_str());
    }
    print_discovery(transport);

    transport.messages.clear();
    bridge.publish_profile(transport, ir);
    bridge.publish_ack(transport, "queued_event");
    const bool meta_deferred = transport.messages.empty();
    poll_bridge(bridge, transport, ir, 20U);
    printf("META_DEFERRED\t%d\t%d\t%d\n",
           meta_deferred ? 1 : 0,
           has_message(transport, "event", "queued_event") ? 1 : 0,
           has_message(transport, "ac/1/profile", NULL) ? 1 : 0);

    struct TextCase
    {
        const char *name;
        const char *payload;
        const char *state_payload;
        AcStateField field;
        const char *state_value;
    };
    const TextCase mode_cases[] = {
        {"mode_off", "off", "off", AcStateField::Mode, "off"},
        {"mode_auto", "auto", "auto", AcStateField::Mode, "auto"},
        {"mode_cool", "cool", "cool", AcStateField::Mode, "cool"},
        {"mode_heat", "heat", "heat", AcStateField::Mode, "heat"},
        {"mode_dry", "dry", "dry", AcStateField::Mode, "dry"},
        {"mode_fan", "fan_only", "fan_only", AcStateField::Mode, "fan"},
    };
    for (const TextCase &test : mode_cases)
    {
        run_ac_case(bridge, transport, ir, test.name,
                    "ac/1/mode/set", test.payload,
                    "ac/1/mode/state", test.state_payload, 2U,
                    test.field, test.state_value);
    }

    run_ac_case(bridge, transport, ir, "power_off",
                "ac/1/power/set", "OFF", "ac/1/power/state", "OFF", 2U,
                AcStateField::Power, "false");
    run_ac_case(bridge, transport, ir, "power_on",
                "ac/1/power/set", "ON", "ac/1/power/state", "ON", 2U,
                AcStateField::Power, "true");
    run_ac_case(bridge, transport, ir, "temperature",
                "ac/1/temperature/set", "26", "ac/1/temperature/state", "26", 1U,
                AcStateField::Degrees, "26");
    run_ac_case(bridge, transport, ir, "temperature_repeat",
                "ac/1/temperature/set", "26", "ac/1/temperature/state", "26", 1U,
                AcStateField::Degrees, "26");

    const TextCase fan_cases[] = {
        {"fan_auto", "自动", "自动", AcStateField::Fan, "auto"},
        {"fan_min", "最小", "最小", AcStateField::Fan, "min"},
        {"fan_low", "低", "低", AcStateField::Fan, "low"},
        {"fan_medium", "中", "中", AcStateField::Fan, "medium"},
        {"fan_medium_high", "中高", "中高", AcStateField::Fan, "mediumHigh"},
        {"fan_high", "高", "高", AcStateField::Fan, "high"},
        {"fan_max", "最大", "最大", AcStateField::Fan, "max"},
    };
    for (const TextCase &test : fan_cases)
    {
        run_ac_case(bridge, transport, ir, test.name,
                    "ac/1/fan/set", test.payload,
                    "ac/1/fan/state", test.state_payload, 1U,
                    test.field, test.state_value);
    }

    const TextCase swingv_cases[] = {
        {"swingv_off", "关闭", "关闭", AcStateField::SwingV, "off"},
        {"swingv_auto", "自动", "自动", AcStateField::SwingV, "auto"},
        {"swingv_highest", "最高", "最高", AcStateField::SwingV, "highest"},
        {"swingv_high", "偏高", "偏高", AcStateField::SwingV, "high"},
        {"swingv_upper_middle", "中上", "中上", AcStateField::SwingV, "upperMiddle"},
        {"swingv_middle", "中间", "中间", AcStateField::SwingV, "middle"},
        {"swingv_low", "偏低", "偏低", AcStateField::SwingV, "low"},
        {"swingv_lowest", "最低", "最低", AcStateField::SwingV, "lowest"},
    };
    for (const TextCase &test : swingv_cases)
    {
        run_ac_case(bridge, transport, ir, test.name,
                    "ac/1/swingv/set", test.payload,
                    "ac/1/swingv/state", test.state_payload, 1U,
                    test.field, test.state_value);
    }

    const TextCase swingh_cases[] = {
        {"swingh_off", "关闭", "关闭", AcStateField::SwingH, "off"},
        {"swingh_auto", "自动", "自动", AcStateField::SwingH, "auto"},
        {"swingh_left_max", "最左", "最左", AcStateField::SwingH, "leftMax"},
        {"swingh_left", "左", "左", AcStateField::SwingH, "left"},
        {"swingh_middle", "中间", "中间", AcStateField::SwingH, "middle"},
        {"swingh_right", "右", "右", AcStateField::SwingH, "right"},
        {"swingh_right_max", "最右", "最右", AcStateField::SwingH, "rightMax"},
        {"swingh_wide", "广角", "广角", AcStateField::SwingH, "wide"},
    };
    for (const TextCase &test : swingh_cases)
    {
        run_ac_case(bridge, transport, ir, test.name,
                    "ac/1/swingh/set", test.payload,
                    "ac/1/swingh/state", test.state_payload, 1U,
                    test.field, test.state_value);
    }

    struct BoolCase { const char *field; AcStateField state_field; };
    const BoolCase bool_cases[] = {
        {"quiet", AcStateField::Quiet}, {"turbo", AcStateField::Turbo},
        {"econo", AcStateField::Econo}, {"light", AcStateField::Light},
        {"filter", AcStateField::Filter}, {"clean", AcStateField::Clean},
        {"beep", AcStateField::Beep}, {"ifeel", AcStateField::IFeel},
    };
    for (const BoolCase &test : bool_cases)
    {
        char name[48];
        char command_suffix[64];
        char state_suffix[64];
        snprintf(command_suffix, sizeof(command_suffix), "ac/1/%s/set", test.field);
        snprintf(state_suffix, sizeof(state_suffix), "ac/1/%s/state", test.field);
        snprintf(name, sizeof(name), "%s_on", test.field);
        run_ac_case(bridge, transport, ir, name,
                    command_suffix, "ON", state_suffix, "ON", 1U,
                    test.state_field, "true");
        snprintf(name, sizeof(name), "%s_off", test.field);
        run_ac_case(bridge, transport, ir, name,
                    command_suffix, "OFF", state_suffix, "OFF", 1U,
                    test.state_field, "false");
    }

    transport.messages.clear();
    TransportPacket json_packet = {{TransportKind::Mqtt, 0}, {}, {}};
    snprintf(json_packet.topic, sizeof(json_packet.topic), "%s/ac/1/json/set", kBaseTopic);
    snprintf(json_packet.payload,
             sizeof(json_packet.payload),
             "%s",
             "{\"kind\":\"ac_set\",\"power\":true,\"mode\":\"cool\",\"degrees\":27,"
             "\"fanspeed\":\"high\",\"swingv\":\"lowest\",\"swingh\":\"wide\","
             "\"quiet\":true,\"turbo\":false,\"econo\":true,\"light\":false,"
             "\"filter\":true,\"clean\":false,\"beep\":true,\"ifeel\":false}");
    const int multi_apply_before = ir.apply_count;
    const int multi_send_before = ir.ir_send_count;
    bool multi_changed = false;
    const bool multi_handled = bridge.handle_packet(json_packet, transport, ir, &multi_changed);
    AirconStatus multi_status;
    ir.status(&multi_status);
    const bool multi_state = multi_status.power &&
                             (0 == strcmp(multi_status.mode, "cool")) &&
                             (fabsf(multi_status.degrees - 27.0f) < 0.01f) &&
                             (0 == strcmp(multi_status.fanspeed, "high")) &&
                             (0 == strcmp(multi_status.swingv, "lowest")) &&
                             (0 == strcmp(multi_status.swingh, "wide")) &&
                             multi_status.quiet && !multi_status.turbo &&
                             multi_status.econo && !multi_status.light &&
                             multi_status.filter && !multi_status.clean &&
                             multi_status.beep && !multi_status.ifeel;
    const bool multi_immediate_empty = transport.messages.empty();
    poll_bridge(bridge, transport, ir, 650U);
    const bool multi_feedback = has_message(transport, "ac/1/mode/state", "cool") &&
                                has_message(transport, "ac/1/temperature/state", "27") &&
                                has_message(transport, "ac/1/fan/state", "高") &&
                                has_message(transport, "ac/1/quiet/state", "ON") &&
                                has_message(transport, "ac/1/econo/state", "ON") &&
                                has_message(transport, "ac/1/filter/state", "ON") &&
                                has_message(transport, "ac/1/beep/state", "ON");
    printf("AC_MULTI\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n",
           multi_handled ? 1 : 0,
           multi_changed ? 1 : 0,
           ir.apply_count - multi_apply_before,
           ir.ir_send_count - multi_send_before,
           multi_state ? 1 : 0,
           multi_feedback ? 1 : 0,
           (multi_immediate_empty && (ir.ir_send_count == (multi_send_before + 1))) ? 1 : 0);

    transport.messages.clear();
    const char *const burst_suffixes[] = {
        "ac/1/temperature/set",
        "ac/1/fan/set",
        "ac/1/swingv/set",
        "ac/1/quiet/set",
        "ac/1/mode/set",
        "ac/1/power/set",
    };
    const char *const burst_payloads[] = {"25", "最大", "最低", "OFF", "heat", "ON"};
    const int burst_send_before = ir.ir_send_count;
    bool burst_handled = true;
    for (size_t i = 0U; i < (sizeof(burst_suffixes) / sizeof(burst_suffixes[0])); i++)
    {
        TransportPacket burst_packet = {{TransportKind::Mqtt, 0}, {}, {}};
        snprintf(burst_packet.topic,
                 sizeof(burst_packet.topic),
                 "%s/%s",
                 kBaseTopic,
                 burst_suffixes[i]);
        snprintf(burst_packet.payload,
                 sizeof(burst_packet.payload),
                 "%s",
                 burst_payloads[i]);
        bool changed = false;
        burst_handled = bridge.handle_packet(burst_packet, transport, ir, &changed) &&
                        changed && burst_handled;
    }
    const bool burst_mqtt_deferred = transport.messages.empty();
    const int burst_send_delta = ir.ir_send_count - burst_send_before;
    poll_bridge(bridge, transport, ir, 650U);
    AirconStatus burst_status;
    ir.status(&burst_status);
    const bool burst_final_state = burst_status.power &&
                                   (0 == strcmp(burst_status.mode, "heat")) &&
                                   (fabsf(burst_status.degrees - 25.0f) < 0.01f) &&
                                   (0 == strcmp(burst_status.fanspeed, "max")) &&
                                   (0 == strcmp(burst_status.swingv, "lowest")) &&
                                   !burst_status.quiet;
    const bool burst_feedback = has_message(transport, "ac/1/mode/state", "heat") &&
                                has_message(transport, "ac/1/temperature/state", "25") &&
                                has_message(transport, "ac/1/fan/state", "最大") &&
                                has_message(transport, "ac/1/quiet/state", "OFF");
    printf("AC_BURST\t%d\t%d\t%d\t%d\t%d\n",
           burst_handled ? 1 : 0,
           burst_mqtt_deferred ? 1 : 0,
           burst_send_delta,
           burst_final_state ? 1 : 0,
           burst_feedback ? 1 : 0);

    transport.messages.clear();
    ir.start_learning();
    bridge.publish_state(transport, ir);
    transport.pending_packet = true;
    bridge.poll(transport, ir);
    const size_t preempted_count = transport.messages.size();
    transport.pending_packet = false;
    bridge.poll(transport, ir);
    printf("PREEMPT\t%u\t%u\t%s\n",
           static_cast<unsigned int>(preempted_count),
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.back().topic.c_str());
    ir.stop_learning();
    bridge.publish_state(transport, ir);
    poll_bridge(bridge, transport, ir, 100U);

    transport.messages.clear();
    snprintf(generic.last_key, sizeof(generic.last_key), "%s", "volume_up");
    bridge.publish_generic_state(transport, generic);
    bridge.poll(transport, ir);
    const size_t generic_fast_count = transport.messages.size();
    poll_bridge(bridge, transport, ir, 120U);
    printf("GENERIC_FAST\t%u\t%u\t%s\t%s\n",
           static_cast<unsigned int>(generic_fast_count),
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.front().topic.c_str(),
           transport.messages.empty() ? "" : transport.messages.front().payload.c_str());

    transport.messages.clear();
    snprintf(generic.command_names[0], sizeof(generic.command_names[0]), "%s", "电视电源");
    bridge.publish_generic_state(transport, generic);
    poll_bridge(bridge, transport, ir, 80U);
    printf("GENERIC_RENAME\t%u\t%u\n",
           static_cast<unsigned int>(transport.messages.size()),
           static_cast<unsigned int>(discovery_count(transport)));

    GenericIrDeviceStatus aircon_slot = {};
    snprintf(aircon_slot.type, sizeof(aircon_slot.type), "%s", "aircon");
    snprintf(aircon_slot.type_label, sizeof(aircon_slot.type_label), "%s", "空调");
    snprintf(aircon_slot.device_name, sizeof(aircon_slot.device_name), "%s", "空调");
    transport.messages.clear();
    bridge.publish_generic_state(transport, aircon_slot);
    poll_bridge(bridge, transport, ir, 160U);
    printf("GENERIC_TO_AIRCON\t%u\t%d\t%d\t%d\t%d\t%d\t%d\n",
           static_cast<unsigned int>(discovery_count(transport)),
           has_message(transport, "device/type/state", "空调") ? 1 : 0,
           has_message(transport, "device/name/state", "空调") ? 1 : 0,
           has_message(transport, "device/learned_count/state", "0") ? 1 : 0,
           has_message(transport, "device/button/1/learned", "OFF") ? 1 : 0,
           has_message(transport, "device/button/1/protocol", "未学习") ? 1 : 0,
           has_message(transport, "device/button/1/name/state", "") ? 1 : 0);

    transport.messages.clear();
    bridge.publish_generic_state(transport, generic);
    poll_bridge(bridge, transport, ir, 160U);
    printf("AIRCON_TO_GENERIC\t%u\t%d\t%d\t%d\t%d\t%d\n",
           static_cast<unsigned int>(discovery_count(transport)),
           has_message(transport, "device/type/state", "电视") ? 1 : 0,
           has_message(transport, "device/name/state", "客厅电视") ? 1 : 0,
           has_message(transport, "device/learned_count/state", "2") ? 1 : 0,
           has_message(transport, "device/button/1/learned", "ON") ? 1 : 0,
           has_message(transport, "device/button/1/protocol", "NEC") ? 1 : 0);

    bool slot_valid[APP_PROFILE_SLOT_COUNT] = {};
    bool slot_generic[APP_PROFILE_SLOT_COUNT] = {};
    char slot_protocols[APP_PROFILE_SLOT_COUNT][24] = {};
    slot_valid[9] = true;
    slot_generic[9] = true;
    snprintf(slot_protocols[9], sizeof(slot_protocols[9]), "%s", "客厅电视");
    transport.messages.clear();
    bridge.publish_slot_state(transport,
                              9U,
                              APP_PROFILE_SLOT_COUNT,
                              false,
                              slot_valid,
                              slot_generic,
                              slot_protocols);
    poll_bridge(bridge, transport, ir, 80U);
    printf("SLOT_TYPE_GENERIC\t%d\n",
           has_message(transport, "profile/active_type/state", "普通遥控器") ? 1 : 0);
    transport.messages.clear();
    bridge.publish_slot_state(transport,
                              8U,
                              APP_PROFILE_SLOT_COUNT,
                              false,
                              slot_valid,
                              slot_generic,
                              slot_protocols);
    poll_bridge(bridge, transport, ir, 10U);
    printf("SLOT_DELTA\t%u\t%s\t%s\n",
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.front().topic.c_str(),
           transport.messages.empty() ? "" : transport.messages.front().payload.c_str());

    transport.messages.clear();
    snprintf(slot_protocols[9], sizeof(slot_protocols[9]), "%s", "电视-已学习");
    bridge.publish_slot_state(transport,
                              8U,
                              APP_PROFILE_SLOT_COUNT,
                              false,
                              slot_valid,
                              slot_generic,
                              slot_protocols);
    poll_bridge(bridge, transport, ir, 10U);
    printf("SLOT_PROTOCOL_DELTA\t%u\t%s\t%s\n",
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.front().topic.c_str(),
           transport.messages.empty() ? "" : transport.messages.front().payload.c_str());

    transport.messages.clear();
    transport.connected = false;
    transport.status_version++;
    bridge.poll(transport, ir);
    transport.connected = true;
    transport.status_version++;
    bridge.publish_slot_state(transport,
                              8U,
                              APP_PROFILE_SLOT_COUNT,
                              false,
                              slot_valid,
                              slot_generic,
                              slot_protocols);
    bridge.publish_generic_state(transport, generic);
    poll_bridge(bridge, transport, ir, 700U);
    bridge.status(&status);
    printf("RECONNECT_FULL\t%d\t%u\t%u\t%u\t%d\t%d\t%d\t%d\n",
           status.discovery_published ? 1 : 0,
           static_cast<unsigned int>(transport.messages.size()),
           static_cast<unsigned int>(discovery_count(transport)),
           static_cast<unsigned int>(configured_discovery_count(transport)),
           has_message(transport, "profile/active_slot/state", "槽位9") ? 1 : 0,
           has_message(transport, "profile/active_type/state", "未设置") ? 1 : 0,
           has_message(transport, "device/type/state", "电视") ? 1 : 0,
           has_message(transport, "device/button/1/protocol", "NEC") ? 1 : 0);

    EspAtTransport retry_transport;
    retry_transport.fail_publish_at = 5;
    HomeAssistantBridge retry_bridge;
    AirconIrService retry_ir;
    retry_bridge.begin(retry_transport);
    poll_bridge(retry_bridge, retry_transport, retry_ir, 6U);
    retry_bridge.status(&status);
    printf("RETRY_FIRST\t%d\n", status.discovery_published ? 1 : 0);
    retry_transport.fail_publish_at = -1;
    poll_bridge(retry_bridge, retry_transport, retry_ir, 300U);
    retry_bridge.status(&status);
    printf("RETRY_SECOND\t%d\n", status.discovery_published ? 1 : 0);

    transport.messages.clear();
    snprintf(generic.last_key, sizeof(generic.last_key), "%s", "power");
    bridge.publish_generic_state(transport, generic);
    transport.fail_publish_at = transport.publish_calls;
    bridge.poll(transport, ir);
    printf("GENERIC_RETRY_FIRST\t%u\n",
           static_cast<unsigned int>(transport.messages.size()));
    transport.fail_publish_at = -1;
    bridge.poll(transport, ir);
    printf("GENERIC_RETRY_SECOND\t%u\t%s\n",
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.back().topic.c_str());
    return 0;
}
