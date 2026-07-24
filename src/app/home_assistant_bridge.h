#ifndef APP_HOME_ASSISTANT_BRIDGE_H_
#define APP_HOME_ASSISTANT_BRIDGE_H_

#include <stddef.h>
#include <stdint.h>

#include "app/aircon_ir_service.h"
#include "app/esp_at_transport.h"
#include "app/generic_ir_device_service.h"

struct HomeAssistantStatus
{
    bool enabled;
    bool mqtt_configured;
    bool discovery_published;
    bool subscriptions_ready;
    bool profile_restored;
    char base_topic[80];
};

class HomeAssistantBridge
{
public:
    HomeAssistantBridge();

    void begin(EspAtTransport &transport);
    void poll(EspAtTransport &transport, AirconIrService &ir);
    bool handle_packet(const TransportPacket &packet,
                       EspAtTransport &transport,
                       AirconIrService &ir,
                       bool *profile_changed);
    void publish_state(EspAtTransport &transport, const AirconIrService &ir);
    void publish_profile(EspAtTransport &transport, const AirconIrService &ir);
    void publish_slot_state(EspAtTransport &transport,
                            uint8_t active_slot,
                            uint8_t slot_count,
                            bool learning,
                            const bool *slot_valid,
                            const char slot_protocols[][24]);
    bool publish_generic_state(EspAtTransport &transport, const GenericIrDeviceStatus &status);
    void publish_ack(EspAtTransport &transport, const char *kind);
    void status(HomeAssistantStatus *out) const;

private:
    bool should_enable() const;
    void ensure_mqtt(EspAtTransport &transport);
    void publish_discovery(EspAtTransport &transport);
    void publish_generic_discovery(EspAtTransport &transport, const GenericIrDeviceStatus &status);
    void publish_availability(EspAtTransport &transport, bool online);
    void publish_network_state(EspAtTransport &transport);
    void subscribe_commands(EspAtTransport &transport);
    void publish_error(EspAtTransport &transport, const char *code);
    bool apply_command(const char *topic,
                       const char *payload,
                       EspAtTransport &transport,
                       AirconIrService &ir,
                       bool *profile_changed);
    bool apply_ac_json(const char *json,
                       EspAtTransport &transport,
                       AirconIrService &ir,
                       bool *profile_changed);
    bool restore_profile(const char *json,
                         EspAtTransport &transport,
                         AirconIrService &ir,
                         bool *profile_changed);
    bool matches_topic(const char *topic, const char *suffix) const;
    void make_topic(char *out, size_t out_size, const char *suffix) const;

    bool mqtt_configured_;
    bool discovery_published_;
    bool subscriptions_ready_;
    bool profile_restored_;
    uint32_t next_mqtt_connect_ms_;
    uint32_t last_mqtt_status_version_;
};

#endif
