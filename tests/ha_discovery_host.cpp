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

    HomeAssistantStatus status = {};
    bridge.status(&status);
    printf("SUCCESS\t%d\t%d\t%u\t%u\t%u\n",
           status.discovery_published ? 1 : 0,
           generic_published ? 1 : 0,
           static_cast<unsigned int>(discovery_count(transport)),
           static_cast<unsigned int>(configured_discovery_count(transport)),
           static_cast<unsigned int>(transport.subscriptions.size()));
    print_discovery(transport);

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

    EspAtTransport generic_retry_transport;
    generic_retry_transport.fail_publish_at = 1;
    HomeAssistantBridge generic_retry_bridge;
    printf("GENERIC_RETRY_FIRST\t%d\n",
           generic_retry_bridge.publish_generic_state(generic_retry_transport, generic) ? 1 : 0);
    generic_retry_transport.fail_publish_at = -1;
    printf("GENERIC_RETRY_SECOND\t%d\n",
           generic_retry_bridge.publish_generic_state(generic_retry_transport, generic) ? 1 : 0);
    return 0;
}
