#ifndef APP_GENERIC_IR_DEVICE_SERVICE_H_
#define APP_GENERIC_IR_DEVICE_SERVICE_H_

#include <stddef.h>
#include <stdint.h>

#include "app/aircon_ir_service.h"
#include "app/app_board_config.h"
#include "app/profile_store.h"

enum class GenericIrCommand : uint8_t
{
    Power = 0,
    Mute,
    VolumeUp,
    VolumeDown,
    ChannelUp,
    ChannelDown,
    Up,
    Down,
    Ok,
    Back,
    Button11,
    Button12,
    Button13,
    Button14,
    Button15,
    Button16,
    Button17,
    Button18,
    Button19,
    Button20,
    Button21,
    Button22,
    Button23,
    Button24,
    Button25,
    Button26,
    Button27,
    Button28,
    Button29,
    Button30,
    Count,
};

struct GenericIrDeviceStatus
{
    char type[16];
    char type_label[16];
    char device_name[24];
    bool learning;
    char learning_key[20];
    char last_key[20];
    uint8_t learned_count;
    bool command_valid[APP_GENERIC_IR_COMMAND_COUNT];
    char command_names[APP_GENERIC_IR_COMMAND_COUNT][24];
    char command_protocols[APP_GENERIC_IR_COMMAND_COUNT][24];
};

class GenericIrDeviceService
{
public:
    GenericIrDeviceService();

    void begin();
    bool load_from_slot(uint8_t slot, const char *metadata_json, ProfileStore &store);
    bool create_slot(uint8_t slot, const char *type, ProfileStore &store);
    bool migrate_legacy_slot(uint8_t slot, const char *metadata_json, ProfileStore &store);
    void deactivate();
    bool set_type(const char *type, ProfileStore &store);
    bool start_learning(GenericIrCommand command, AirconIrService &ir);
    void stop_learning(AirconIrService &ir);
    bool handle_capture(AirconIrService &ir, ProfileStore &store, char *error, size_t error_size);
    bool send(GenericIrCommand command,
              AirconIrService &ir,
              ProfileStore &store,
              char *error,
              size_t error_size);
    bool clear(GenericIrCommand command, ProfileStore &store);
    bool rename(GenericIrCommand command, const char *name, ProfileStore &store);
    bool rename_device(const char *name, ProfileStore &store);
    bool next_unlearned(GenericIrCommand *out) const;
    bool is_learning() const;
    GenericIrCommand learning_command() const;
    const char *button_name(GenericIrCommand command) const;
    const char *device_name() const;
    void status(GenericIrDeviceStatus *out) const;
    void state_json(char *out, size_t out_size) const;

    static const char *command_key(GenericIrCommand command);
    static const char *command_label(GenericIrCommand command);
    static bool parse_command(const char *key, GenericIrCommand *out);
    static const char *type_label(const char *type);

private:
    bool save_meta(ProfileStore &store);
    bool save_names(ProfileStore &store);
    void load_names(const char *metadata_json);
    void refresh_commands(ProfileStore &store);
    void update_command_summary(GenericIrCommand command, const char *json);
    uint32_t next_generation(ProfileStore &store) const;
    static uint8_t command_index(GenericIrCommand command);
    uint16_t command_slot(GenericIrCommand command) const;
    uint8_t type_index() const;

    bool active_;
    uint8_t active_slot_;
    uint32_t generation_;
    char type_[16];
    char device_name_[24];
    int8_t learning_command_;
    char last_key_[20];
    bool command_valid_[APP_GENERIC_IR_COMMAND_COUNT];
    char command_names_[APP_GENERIC_IR_COMMAND_COUNT][24];
    char command_protocols_[APP_GENERIC_IR_COMMAND_COUNT][24];
};

#endif
