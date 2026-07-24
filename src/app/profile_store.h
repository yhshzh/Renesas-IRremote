#ifndef APP_PROFILE_STORE_H_
#define APP_PROFILE_STORE_H_

#include <stddef.h>
#include <stdint.h>

#include "app/app_board_config.h"

struct ProfileStoreStatus
{
    bool enabled;
    bool ready;
    bool restored;
    bool last_save_ok;
    uint32_t jedec_id;
    uint32_t load_count;
    uint32_t save_count;
    char last_error[32];
};

class ProfileStore
{
public:
    ProfileStore();

    void begin();
    bool load(char *json, size_t json_size);
    bool load_slot(uint16_t slot, char *json, size_t json_size);
    bool load_slot_pair(uint16_t slot_a, uint16_t slot_b, char *json, size_t json_size);
    bool save(const char *json);
    bool save_slot(uint16_t slot, const char *json);
    bool save_slot_pair(uint16_t slot_a, uint16_t slot_b, const char *json);
    void status(ProfileStoreStatus *out) const;

private:
    bool load_slot_record(uint16_t slot, char *json, size_t json_size, uint32_t *sequence);
    bool save_slot_record(uint16_t slot, const char *json, uint32_t sequence);
    bool slot_sequence(uint16_t slot, uint32_t *sequence);
    bool slot_address(uint16_t slot, uint32_t *out);
    bool open_flash();
    bool read_jedec_id(uint32_t *out);
    bool read_bytes(uint32_t address, uint8_t *out, size_t length);
    bool erase_sector(uint32_t address);
    bool write_bytes(uint32_t address, const uint8_t *data, size_t length);
    bool wait_ready(uint32_t timeout_ms);
    void set_error(const char *error);

    bool ready_;
    bool restored_;
    bool last_save_ok_;
    uint32_t jedec_id_;
    uint32_t load_count_;
    uint32_t save_count_;
    char last_error_[32];
};

#endif
