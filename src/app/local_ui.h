#ifndef APP_LOCAL_UI_H_
#define APP_LOCAL_UI_H_

#include <stddef.h>
#include <stdint.h>

#include "app/aircon_ir_service.h"
#include "app/esp_at_transport.h"
#include "app/generic_ir_device_service.h"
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
    GenericTypeNext,
    GenericLearnNew,
    GenericPower,
    GenericMute,
    GenericVolumeUp,
    GenericVolumeDown,
    GenericChannelUp,
    GenericChannelDown,
    GenericUp,
    GenericDown,
    GenericOk,
    GenericBack,
    GenericButton11,
    GenericButton12,
    GenericButton13,
    GenericButton14,
    GenericButton15,
    GenericButton16,
    GenericButton17,
    GenericButton18,
    GenericButton19,
    GenericButton20,
    GenericLearnPower,
    GenericLearnMute,
    GenericLearnVolumeUp,
    GenericLearnVolumeDown,
    GenericLearnChannelUp,
    GenericLearnChannelDown,
    GenericLearnUp,
    GenericLearnDown,
    GenericLearnOk,
    GenericLearnBack,
    GenericLearnButton11,
    GenericLearnButton12,
    GenericLearnButton13,
    GenericLearnButton14,
    GenericLearnButton15,
    GenericLearnButton16,
    GenericLearnButton17,
    GenericLearnButton18,
    GenericLearnButton19,
    GenericLearnButton20,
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
    void set_profile_slot_summary(uint8_t slot, bool valid, const char *summary, bool generic = false);
    void set_home_assistant_status(const HomeAssistantStatus &status);
    void set_generic_device_status(const GenericIrDeviceStatus &status);
    LocalUiAction poll(const AirconIrService &ir, const EspAtTransport &transport);
    void notify(const char *message);
    void diagnostics_json(char *out, size_t out_size) const;

private:
    uint32_t last_button_poll_ms_;
    uint32_t last_frame_ms_;
    bool started_;
};

#endif
