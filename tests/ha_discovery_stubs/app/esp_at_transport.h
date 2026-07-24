#ifndef TEST_ESP_AT_TRANSPORT_H_
#define TEST_ESP_AT_TRANSPORT_H_

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

enum class TransportKind
{
    Tcp,
    Ble,
    Mqtt,
};

struct TransportLink
{
    TransportKind kind;
    int id;
};

struct TransportPacket
{
    TransportLink link;
    char topic[128];
    char payload[768];
};

struct TransportStatus
{
    bool tcp_connected;
    bool ble_connected;
    bool mqtt_connected;
    bool wifi_provisioning;
    char ap_ip[24];
    char station_ssid[64];
    char station_ip[24];
    uint32_t at_error_count;
};

struct TestMqttMessage
{
    std::string topic;
    std::string payload;
    bool retain;
};

class EspAtTransport
{
public:
    bool connected = true;
    bool pending_packet = false;
    int fail_publish_at = -1;
    int publish_calls = 0;
    uint32_t status_version = 1U;
    std::vector<TestMqttMessage> messages;
    std::vector<std::string> subscriptions;

    bool configure_mqtt(const char *, const char *, const char *, const char *, uint16_t, const char *, const char *)
    {
        connected = true;
        status_version++;
        return true;
    }

    bool mqtt_subscribe(const char *topic)
    {
        const std::string value = (NULL == topic) ? "" : topic;
        for (const std::string &subscription : subscriptions)
        {
            if (subscription == value)
            {
                return true;
            }
        }
        if (subscriptions.size() >= 10U)
        {
            return false;
        }
        subscriptions.push_back(value);
        return true;
    }

    bool mqtt_publish(const char *topic, const char *payload, bool retain)
    {
        const int call = publish_calls++;
        if (!connected || (call == fail_publish_at))
        {
            return false;
        }
        messages.push_back({(NULL == topic) ? "" : topic,
                            (NULL == payload) ? "" : payload,
                            retain});
        return true;
    }

    bool mqtt_connected() const
    {
        return connected;
    }

    bool has_pending_packet() const
    {
        return pending_packet;
    }

    void reset_wifi() {}
    void reset_ble() {}

    uint32_t mqtt_status_version() const
    {
        return status_version;
    }

    void status(TransportStatus *out) const
    {
        if (NULL == out)
        {
            return;
        }
        memset(out, 0, sizeof(*out));
        out->mqtt_connected = connected;
        snprintf(out->station_ssid, sizeof(out->station_ssid), "%s", "test_wifi");
        snprintf(out->station_ip, sizeof(out->station_ip), "%s", "192.168.3.42");
    }
};

#endif
