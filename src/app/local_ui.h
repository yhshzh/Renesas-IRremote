#ifndef APP_LOCAL_UI_H_
#define APP_LOCAL_UI_H_

#include <stddef.h>
#include <stdint.h>

#include "app/aircon_ir_service.h"
#include "app/esp_at_transport.h"
#include "app/home_assistant_bridge.h"

enum class LocalUiAction
{
    None,
    PowerToggle,
    TempUp,
    TempDown,
    ModeNext,
    FanNext,
    SwingVNext,
    SwingHNext,
    TurboToggle,
    QuietToggle,
    EconoToggle,
    LightToggle,
    FilterToggle,
    CleanToggle,
    BeepToggle,
    IFeelToggle,
    StartLearning,
    StopLearning,
    SelectSlot1,
    SelectSlot2,
    SelectSlot3,
    SelectSlot4,
    SlotNext,
    SlotPrevious,
    ReloadSlot,
    ResetBle,
    ResetWifi,
    ResetMqtt,
    StartWifiProvisioning,
    BroadcastState,
};

class LocalUi
{
public:
    LocalUi();

    void begin();
    void set_profile_slot(uint8_t active_slot, uint8_t slot_count);
    void set_profile_slot_summary(uint8_t slot, bool valid, const char *protocol);
    void set_home_assistant_status(const HomeAssistantStatus &status);
    LocalUiAction poll(const AirconIrService &ir, const EspAtTransport &transport);
    void notify(const char *message);
    void diagnostics_json(char *out, size_t out_size) const;

private:
    uint32_t last_frame_ms_;
    bool started_;
};

#endif
