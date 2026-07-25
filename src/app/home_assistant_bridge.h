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
    uint32_t ac_command_count;
    uint32_t ac_command_success_count;
    uint32_t ac_command_error_count;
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
    void publish_ac_update(EspAtTransport &transport,
                           const AirconIrService &ir,
                           const char *command_json);
    void publish_profile(EspAtTransport &transport, const AirconIrService &ir);
    void publish_slot_state(EspAtTransport &transport,
                            uint8_t active_slot,
                            uint8_t slot_count,
                            bool learning,
                            const bool *slot_valid,
                            const bool *slot_generic,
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
    bool publish_next_ac_state(EspAtTransport &transport);
    bool publish_next_slot_state(EspAtTransport &transport);
    bool publish_next_generic_state(EspAtTransport &transport);
    bool publish_next_meta(EspAtTransport &transport);
    bool publish_next_generic_discovery(EspAtTransport &transport);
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
    uint32_t next_subscription_attempt_ms_;
    uint32_t last_mqtt_status_version_;
    uint32_t ac_command_count_;
    uint32_t ac_command_success_count_;
    uint32_t ac_command_error_count_;
    uint16_t pending_discovery_index_;
    AirconStatus pending_ac_status_;
    char pending_ac_state_json_[900];
    char pending_wifi_ip_[24];
    bool pending_mqtt_connected_;
    uint32_t pending_ac_state_due_ms_;
    uint8_t pending_ac_state_index_;
    bool pending_ac_state_dirty_[22U];
    bool pending_ac_state_;
    bool ac_state_initialized_;
    uint8_t pending_slot_active_;
    uint8_t pending_slot_count_;
    bool pending_slot_learning_;
    uint8_t pending_slot_kind_;
    bool pending_slot_valid_[APP_PROFILE_SLOT_COUNT];
    char pending_slot_protocols_[APP_PROFILE_SLOT_COUNT][24];
    uint8_t pending_slot_state_index_;
    bool pending_slot_state_dirty_[4U + APP_PROFILE_SLOT_COUNT];
    bool pending_slot_state_;
    bool slot_state_initialized_;
    GenericIrDeviceStatus pending_generic_status_;
    uint16_t pending_generic_state_index_;
    bool pending_generic_state_dirty_[6U + (APP_GENERIC_IR_COMMAND_COUNT * 3U)];
    uint8_t pending_generic_discovery_index_;
    bool pending_generic_discovery_dirty_[APP_GENERIC_IR_COMMAND_COUNT * 2U];
    bool pending_generic_state_;
    bool pending_generic_discovery_;
    bool generic_state_initialized_;
    bool generic_discovery_initialized_;
    char pending_profile_[760];
    char pending_event_[48];
    char pending_error_[48];
    bool pending_profile_publish_;
    bool pending_event_publish_;
    bool pending_error_publish_;
    uint8_t next_publish_lane_;
};

#endif
