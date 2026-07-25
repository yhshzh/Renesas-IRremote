#ifndef APP_REMOTE_CONTROLLER_H_
#define APP_REMOTE_CONTROLLER_H_

#include <stddef.h>
#include <stdint.h>

#include "app/aircon_ir_service.h"
#include "app/esp_at_transport.h"
#include "app/generic_ir_device_service.h"
#include "app/home_assistant_bridge.h"
#include "app/local_ui.h"
#include "app/profile_store.h"

class RemoteController
{
public:
    RemoteController();

    void begin();
    void poll();

private:
    static constexpr uint8_t kDeferredUiActionCapacity = 16U;
    static constexpr uint32_t kProfileSaveDelayMs = 500U;
    static constexpr uint32_t kControllerStateSaveDelayMs = 500U;
    static constexpr uint32_t kControllerStateSaveRetryMs = 5000U;

    static void transport_idle_callback(void *context);

    void service_ui_during_transport_wait();
    bool enqueue_ui_action(const LocalUiEvent &event);
    bool dequeue_ui_action(LocalUiEvent *event);
    bool active_slot_is_generic() const;
    bool active_slot_accepts_aircon() const;
    bool packet_targets_aircon(const TransportPacket &packet) const;
    bool ensure_storage_layout();
    void handle_packet(const TransportPacket &packet);
    bool handle_ha_generic_packet(const TransportPacket &packet);
    bool handle_ha_slot_packet(const TransportPacket &packet);
    void handle_local_action(const LocalUiEvent &event);
    bool configure_active_slot(uint8_t type_index);
    void handle_generic_action(GenericIrCommand command);
    bool start_generic_learning(GenericIrCommand command);
    bool send_generic_command(GenericIrCommand command);
    bool apply_local_ac_command(const char *json, const char *notice);
    bool require_ac_profile();
    void make_state_json(char *payload, size_t payload_size, const char *kind);
    void make_diag_json(char *payload, size_t payload_size) const;
    bool load_profile_from_slot(uint8_t slot, bool show_notice);
    void select_profile_slot(uint8_t slot);
    void start_learning_on_slot(uint8_t slot);
    void refresh_profile_slot_summaries();
    void update_profile_slot_summary_from_json(uint8_t slot, const char *json);
    void clear_profile_slot_summary(uint8_t slot);
    bool refresh_generic_active_slot_summary();
    bool matches_ha_topic(const char *topic, const char *suffix) const;
    bool parse_slot_number(const char *value, uint8_t *slot) const;
    void publish_ha_slot_state_if_needed(bool force);
    void publish_ha_generic_state_if_needed(bool force);
    void update_local_ui_context();
    bool connect_configured_wifi();
    bool load_wifi_config(char *ssid, size_t ssid_size, char *password, size_t password_size);
    void save_wifi_config(const char *ssid, const char *password);
    void save_wifi_config_from_transport();
    bool load_controller_state(uint8_t *active_slot);
    void schedule_controller_state_save();
    void flush_controller_state_save();
    void schedule_profile_save();
    void flush_profile_save();
    void save_profile_to_flash();
    void broadcast_state(const char *kind);
    void broadcast_ack(const char *kind);
    void broadcast_error(const char *code);
    void send_error(const TransportLink &link, const char *code);
    void send_ack(const TransportLink &link, const char *kind);

    EspAtTransport transport_;
    AirconIrService ir_;
    GenericIrDeviceService generic_;
    HomeAssistantBridge ha_;
    ProfileStore profile_store_;
    LocalUi ui_;
    uint8_t active_slot_;
    uint8_t persisted_active_slot_;
    bool slot_valid_[APP_PROFILE_SLOT_COUNT];
    bool slot_generic_[APP_PROFILE_SLOT_COUNT];
    char slot_protocols_[APP_PROFILE_SLOT_COUNT][24];
    uint8_t last_ha_active_slot_;
    uint32_t last_wifi_status_version_;
    uint32_t last_wifi_credentials_version_;
    uint32_t last_mqtt_status_version_;
    bool profile_save_pending_;
    uint32_t profile_save_due_ms_;
    bool controller_state_save_pending_;
    uint32_t controller_state_save_due_ms_;
    bool last_ha_learning_;
    bool ha_slot_state_dirty_;
    bool ha_generic_state_dirty_;
    LocalUiEvent deferred_ui_actions_[kDeferredUiActionCapacity];
    uint8_t deferred_ui_action_head_;
    uint8_t deferred_ui_action_tail_;
    uint8_t deferred_ui_action_count_;
};

#endif
