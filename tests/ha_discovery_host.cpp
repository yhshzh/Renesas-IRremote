#include <stdio.h>
#include <string.h>

#include "app/home_assistant_bridge.h"

namespace
{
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
}

int main()
{
    AirconIrService ir;
    EspAtTransport transport;
    HomeAssistantBridge bridge;
    bridge.begin(transport);
    bridge.poll(transport, ir);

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
    poll_bridge(bridge, transport, ir, 220U);

    HomeAssistantStatus status = {};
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
    TransportPacket temperature_packet = {{TransportKind::Mqtt, 0}, {}, {}};
    snprintf(temperature_packet.topic,
             sizeof(temperature_packet.topic),
             "%s",
             "ra4m2_ir/84ffc3c2/ac/1/temperature/set");
    snprintf(temperature_packet.payload, sizeof(temperature_packet.payload), "%s", "26");
    bool profile_changed = false;
    const bool temperature_handled = bridge.handle_packet(temperature_packet,
                                                          transport,
                                                          ir,
                                                          &profile_changed);
    printf("TEMP_COMMAND\t%d\t%d\t%d\t%u\t%s\n",
           temperature_handled ? 1 : 0,
           profile_changed ? 1 : 0,
           ir.apply_count,
           static_cast<unsigned int>(transport.messages.size()),
           ir.last_apply_json);

    transport.messages.clear();
    TransportPacket mode_packet = {{TransportKind::Mqtt, 0}, {}, {}};
    snprintf(mode_packet.topic,
             sizeof(mode_packet.topic),
             "%s",
             "ra4m2_ir/84ffc3c2/ac/1/mode/set");
    snprintf(mode_packet.payload, sizeof(mode_packet.payload), "%s", "heat");
    profile_changed = false;
    const bool mode_handled = bridge.handle_packet(mode_packet, transport, ir, &profile_changed);
    printf("MODE_COMMAND\t%d\t%d\t%d\t%u\t%s\n",
           mode_handled ? 1 : 0,
           profile_changed ? 1 : 0,
           ir.apply_count,
           static_cast<unsigned int>(transport.messages.size()),
           ir.last_apply_json);

    poll_bridge(bridge, transport, ir, 40U);
    transport.messages.clear();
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
    poll_bridge(bridge, transport, ir, 30U);

    transport.messages.clear();
    snprintf(generic.last_key, sizeof(generic.last_key), "%s", "volume_up");
    bridge.publish_generic_state(transport, generic);
    bridge.poll(transport, ir);
    printf("GENERIC_FAST\t%u\t%s\t%s\n",
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.back().topic.c_str(),
           transport.messages.empty() ? "" : transport.messages.back().payload.c_str());
    poll_bridge(bridge, transport, ir, 120U);
    printf("DISCOVERY_STABLE\t%u\n",
           static_cast<unsigned int>(discovery_count(transport)));

    transport.messages.clear();
    snprintf(generic.command_names[0], sizeof(generic.command_names[0]), "%s", "电视电源");
    bridge.publish_generic_state(transport, generic);
    poll_bridge(bridge, transport, ir, 180U);
    printf("DISCOVERY_CHANGED\t%u\n",
           static_cast<unsigned int>(discovery_count(transport)));

    transport.messages.clear();
    bool slot_valid[APP_PROFILE_SLOT_COUNT] = {};
    char slot_protocols[APP_PROFILE_SLOT_COUNT][24] = {};
    slot_valid[9] = true;
    snprintf(slot_protocols[9], sizeof(slot_protocols[9]), "%s", "客厅电视");
    bridge.publish_slot_state(transport,
                              9U,
                              APP_PROFILE_SLOT_COUNT,
                              false,
                              slot_valid,
                              slot_protocols);
    bridge.poll(transport, ir);
    printf("SLOT_FAST\t%u\t%s\t%s\n",
           static_cast<unsigned int>(transport.messages.size()),
           transport.messages.empty() ? "" : transport.messages.back().topic.c_str(),
           transport.messages.empty() ? "" : transport.messages.back().payload.c_str());
    poll_bridge(bridge, transport, ir, 40U);

    EspAtTransport retry_transport;
    retry_transport.fail_publish_at = 5;
    HomeAssistantBridge retry_bridge;
    retry_bridge.begin(retry_transport);
    retry_bridge.poll(retry_transport, ir);
    retry_bridge.status(&status);
    printf("RETRY_FIRST\t%d\n", status.discovery_published ? 1 : 0);

    retry_transport.fail_publish_at = -1;
    retry_bridge.poll(retry_transport, ir);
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
