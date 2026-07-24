#include "app/profile_store.h"

#include <stdio.h>
#include <string.h>

#include "Arduino.h"
#include "hal_data.h"

namespace
{
const uint32_t kProfileMagic = 0x52414952UL; // RAIR
const uint32_t kProfileVersion = 1UL;
const uint32_t kW25Q64SizeBytes = 8UL * 1024UL * 1024UL;
const uint8_t kReadDataCommand = 0x03U;
const uint8_t kJedecIdCommand = 0x9FU;

struct ProfileRecordHeader
{
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    uint32_t length;
    uint32_t crc32;
    uint32_t reserved;
};

uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length)
{
    crc = ~crc;
    for (size_t i = 0U; i < length; i++)
    {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            const uint32_t mask = 0UL - (crc & 1UL);
            crc = (crc >> 1U) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

void store_u32(uint8_t *out, uint32_t value)
{
    out[0] = static_cast<uint8_t>(value & 0xFFU);
    out[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
    out[2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
    out[3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);
}

uint32_t load_u32(const uint8_t *in)
{
    return static_cast<uint32_t>(in[0]) |
           (static_cast<uint32_t>(in[1]) << 8U) |
           (static_cast<uint32_t>(in[2]) << 16U) |
           (static_cast<uint32_t>(in[3]) << 24U);
}

void encode_header(uint8_t *out, const ProfileRecordHeader &header)
{
    store_u32(out + 0U, header.magic);
    store_u32(out + 4U, header.version);
    store_u32(out + 8U, header.sequence);
    store_u32(out + 12U, header.length);
    store_u32(out + 16U, header.crc32);
    store_u32(out + 20U, header.reserved);
}

ProfileRecordHeader decode_header(const uint8_t *in)
{
    ProfileRecordHeader header;
    header.magic = load_u32(in + 0U);
    header.version = load_u32(in + 4U);
    header.sequence = load_u32(in + 8U);
    header.length = load_u32(in + 12U);
    header.crc32 = load_u32(in + 16U);
    header.reserved = load_u32(in + 20U);
    return header;
}

uint8_t *flash_address(uint32_t address)
{
    return reinterpret_cast<uint8_t *>(QSPI_DEVICE_START_ADDRESS + address);
}
}

ProfileStore::ProfileStore() :
    ready_(false),
    restored_(false),
    last_save_ok_(false),
    jedec_id_(0U),
    load_count_(0U),
    save_count_(0U),
    last_error_()
{
}

void ProfileStore::begin()
{
#if APP_PROFILE_FLASH_ENABLE
    if (!open_flash())
    {
        return;
    }

    if (!read_jedec_id(&jedec_id_))
    {
        set_error("jedec_failed");
        return;
    }

    if (0U == jedec_id_)
    {
        set_error("jedec_zero");
        return;
    }

    ready_ = true;
    set_error("");
#else
    set_error("disabled");
#endif
}

bool ProfileStore::load(char *json, size_t json_size)
{
    return load_slot(0U, json, json_size);
}

bool ProfileStore::load_slot(uint16_t slot, char *json, size_t json_size)
{
    return load_slot_record(slot, json, json_size, NULL);
}

bool ProfileStore::load_slot_record(uint16_t slot,
                                    char *json,
                                    size_t json_size,
                                    uint32_t *sequence)
{
#if APP_PROFILE_FLASH_ENABLE
    if ((NULL == json) || (0U == json_size))
    {
        return false;
    }
    json[0] = '\0';

    if (!ready_)
    {
        set_error("flash_not_ready");
        return false;
    }

    uint32_t address = 0U;
    if (!slot_address(slot, &address))
    {
        return false;
    }

    restored_ = false;
    uint8_t header_raw[sizeof(ProfileRecordHeader)];
    if (!read_bytes(address, header_raw, sizeof(header_raw)))
    {
        return false;
    }

    const ProfileRecordHeader header = decode_header(header_raw);
    if ((kProfileMagic != header.magic) || (kProfileVersion != header.version))
    {
        set_error("no_profile");
        return false;
    }

    if ((0U == header.length) ||
        (header.length >= json_size) ||
        (header.length > APP_PROFILE_FLASH_MAX_JSON) ||
        ((sizeof(ProfileRecordHeader) + header.length) > APP_PROFILE_FLASH_SECTOR_SIZE))
    {
        set_error("bad_length");
        return false;
    }

    if (!read_bytes(address + sizeof(ProfileRecordHeader),
                    reinterpret_cast<uint8_t *>(json),
                    header.length))
    {
        return false;
    }
    json[header.length] = '\0';

    const uint32_t crc = crc32_update(0U, reinterpret_cast<const uint8_t *>(json), header.length);
    if (crc != header.crc32)
    {
        json[0] = '\0';
        set_error("bad_crc");
        return false;
    }

    if (NULL != sequence)
    {
        *sequence = header.sequence;
    }
    restored_ = true;
    load_count_++;
    set_error("");
    return true;
#else
    (void) slot;
    (void) json;
    (void) json_size;
    set_error("disabled");
    return false;
#endif
}

bool ProfileStore::load_slot_pair(uint16_t slot_a,
                                  uint16_t slot_b,
                                  char *json,
                                  size_t json_size)
{
    uint32_t sequence_a = 0U;
    uint32_t sequence_b = 0U;
    const bool valid_a = load_slot_record(slot_a, json, json_size, &sequence_a);
    const bool valid_b = load_slot_record(slot_b, json, json_size, &sequence_b);

    if (valid_b && (!valid_a || (sequence_b >= sequence_a)))
    {
        return true;
    }
    if (valid_a)
    {
        return load_slot_record(slot_a, json, json_size, NULL);
    }

    json[0] = '\0';
    set_error("no_profile");
    return false;
}

bool ProfileStore::save(const char *json)
{
    return save_slot(0U, json);
}

bool ProfileStore::save_slot(uint16_t slot, const char *json)
{
    return save_slot_record(slot, json, save_count_ + 1U);
}

bool ProfileStore::save_slot_record(uint16_t slot, const char *json, uint32_t sequence)
{
#if APP_PROFILE_FLASH_ENABLE
    if ((NULL == json) || ('\0' == json[0]))
    {
        set_error("empty_profile");
        last_save_ok_ = false;
        return false;
    }

    if (!ready_)
    {
        set_error("flash_not_ready");
        last_save_ok_ = false;
        return false;
    }

    uint32_t address = 0U;
    if (!slot_address(slot, &address))
    {
        last_save_ok_ = false;
        return false;
    }

    const size_t length = strlen(json);
    if ((length > APP_PROFILE_FLASH_MAX_JSON) ||
        ((sizeof(ProfileRecordHeader) + length) > APP_PROFILE_FLASH_SECTOR_SIZE))
    {
        set_error("profile_too_big");
        last_save_ok_ = false;
        return false;
    }

    if (!erase_sector(address))
    {
        last_save_ok_ = false;
        return false;
    }

    uint8_t header_raw[sizeof(ProfileRecordHeader)];
    ProfileRecordHeader header;
    header.magic = kProfileMagic;
    header.version = kProfileVersion;
    header.sequence = sequence;
    header.length = static_cast<uint32_t>(length);
    header.crc32 = crc32_update(0U, reinterpret_cast<const uint8_t *>(json), length);
    header.reserved = 0xFFFFFFFFUL;
    encode_header(header_raw, header);

    // Commit the header last so an interrupted write cannot look complete.
    if (!write_bytes(address + sizeof(ProfileRecordHeader),
                     reinterpret_cast<const uint8_t *>(json),
                     length) ||
        !write_bytes(address, header_raw, sizeof(header_raw)))
    {
        last_save_ok_ = false;
        return false;
    }

    last_save_ok_ = true;
    save_count_++;
    set_error("");
    return true;
#else
    (void) slot;
    (void) json;
    set_error("disabled");
    last_save_ok_ = false;
    return false;
#endif
}

bool ProfileStore::slot_sequence(uint16_t slot, uint32_t *sequence)
{
#if APP_PROFILE_FLASH_ENABLE
    if (NULL == sequence)
    {
        return false;
    }

    uint32_t address = 0U;
    if (!ready_ || !slot_address(slot, &address))
    {
        return false;
    }

    uint8_t header_raw[sizeof(ProfileRecordHeader)];
    if (!read_bytes(address, header_raw, sizeof(header_raw)))
    {
        return false;
    }

    const ProfileRecordHeader header = decode_header(header_raw);
    if ((kProfileMagic != header.magic) ||
        (kProfileVersion != header.version) ||
        (0U == header.length) ||
        (header.length > APP_PROFILE_FLASH_MAX_JSON) ||
        ((sizeof(ProfileRecordHeader) + header.length) > APP_PROFILE_FLASH_SECTOR_SIZE))
    {
        return false;
    }

    uint8_t payload[64];
    uint32_t crc = 0U;
    uint32_t offset = 0U;
    while (offset < header.length)
    {
        size_t chunk = static_cast<size_t>(header.length - offset);
        if (chunk > sizeof(payload))
        {
            chunk = sizeof(payload);
        }
        if (!read_bytes(address + sizeof(ProfileRecordHeader) + offset, payload, chunk))
        {
            return false;
        }
        crc = crc32_update(crc, payload, chunk);
        offset += static_cast<uint32_t>(chunk);
    }
    if (crc != header.crc32)
    {
        return false;
    }

    *sequence = header.sequence;
    return true;
#else
    (void) slot;
    (void) sequence;
    return false;
#endif
}

bool ProfileStore::save_slot_pair(uint16_t slot_a, uint16_t slot_b, const char *json)
{
    uint32_t sequence_a = 0U;
    uint32_t sequence_b = 0U;
    const bool has_a = slot_sequence(slot_a, &sequence_a);
    const bool has_b = slot_sequence(slot_b, &sequence_b);

    const uint32_t latest = (has_a && has_b) ?
                            ((sequence_a >= sequence_b) ? sequence_a : sequence_b) :
                            (has_a ? sequence_a : (has_b ? sequence_b : 0U));
    const uint16_t target = !has_a ? slot_a :
                            (!has_b ? slot_b : ((sequence_a <= sequence_b) ? slot_a : slot_b));
    return save_slot_record(target, json, latest + 1U);
}

void ProfileStore::status(ProfileStoreStatus *out) const
{
    if (NULL == out)
    {
        return;
    }

    memset(out, 0, sizeof(*out));
    out->enabled = (0 != APP_PROFILE_FLASH_ENABLE);
    out->ready = ready_;
    out->restored = restored_;
    out->last_save_ok = last_save_ok_;
    out->jedec_id = jedec_id_;
    out->load_count = load_count_;
    out->save_count = save_count_;
    snprintf(out->last_error, sizeof(out->last_error), "%s", last_error_);
}

bool ProfileStore::slot_address(uint16_t slot, uint32_t *out)
{
    if (NULL == out)
    {
        return false;
    }

    if ((0U == APP_PROFILE_STORAGE_SLOT_COUNT) || (slot >= APP_PROFILE_STORAGE_SLOT_COUNT))
    {
        set_error("bad_slot");
        return false;
    }

    const uint64_t slot_span = static_cast<uint64_t>(slot) * APP_PROFILE_FLASH_SECTOR_SIZE;
    if (slot_span > APP_PROFILE_FLASH_OFFSET)
    {
        set_error("bad_slot_addr");
        return false;
    }

    const uint32_t address = APP_PROFILE_FLASH_OFFSET - static_cast<uint32_t>(slot_span);
    if ((0U != (address % APP_PROFILE_FLASH_SECTOR_SIZE)) ||
        ((address + APP_PROFILE_FLASH_SECTOR_SIZE) > kW25Q64SizeBytes))
    {
        set_error("bad_slot_addr");
        return false;
    }

    *out = address;
    return true;
}

bool ProfileStore::open_flash()
{
    const fsp_err_t err = g_qspi0.p_api->open(g_qspi0.p_ctrl, g_qspi0.p_cfg);
    if ((FSP_SUCCESS != err) && (FSP_ERR_ALREADY_OPEN != err))
    {
        set_error("open_failed");
        return false;
    }
    return true;
}

bool ProfileStore::read_jedec_id(uint32_t *out)
{
    if (NULL == out)
    {
        return false;
    }

    const uint8_t command = kJedecIdCommand;
    uint8_t id[3] = {};
    fsp_err_t err = g_qspi0.p_api->directWrite(g_qspi0.p_ctrl, &command, 1U, true);
    if (FSP_SUCCESS != err)
    {
        set_error("jedec_cmd");
        return false;
    }

    err = g_qspi0.p_api->directRead(g_qspi0.p_ctrl, id, sizeof(id));
    if (FSP_SUCCESS != err)
    {
        set_error("jedec_read");
        return false;
    }

    *out = (static_cast<uint32_t>(id[0]) << 16U) |
           (static_cast<uint32_t>(id[1]) << 8U) |
           static_cast<uint32_t>(id[2]);
    return true;
}

bool ProfileStore::read_bytes(uint32_t address, uint8_t *out, size_t length)
{
    if ((NULL == out) || (0U == length) ||
        ((address + length) > kW25Q64SizeBytes))
    {
        set_error("bad_read");
        return false;
    }

    const uint8_t command[] = {
        kReadDataCommand,
        static_cast<uint8_t>((address >> 16U) & 0xFFU),
        static_cast<uint8_t>((address >> 8U) & 0xFFU),
        static_cast<uint8_t>(address & 0xFFU),
    };

    fsp_err_t err = g_qspi0.p_api->directWrite(g_qspi0.p_ctrl, command, sizeof(command), true);
    if (FSP_SUCCESS != err)
    {
        set_error("read_cmd");
        return false;
    }

    err = g_qspi0.p_api->directRead(g_qspi0.p_ctrl, out, static_cast<uint32_t>(length));
    if (FSP_SUCCESS != err)
    {
        set_error("read_data");
        return false;
    }

    return true;
}

bool ProfileStore::erase_sector(uint32_t address)
{
    if ((0U != (address % APP_PROFILE_FLASH_SECTOR_SIZE)) ||
        ((address + APP_PROFILE_FLASH_SECTOR_SIZE) > kW25Q64SizeBytes))
    {
        set_error("bad_erase");
        return false;
    }

    fsp_err_t err = g_qspi0.p_api->erase(g_qspi0.p_ctrl,
                                         flash_address(address),
                                         APP_PROFILE_FLASH_SECTOR_SIZE);
    if (FSP_SUCCESS != err)
    {
        set_error("erase_failed");
        return false;
    }

    return wait_ready(5000U);
}

bool ProfileStore::write_bytes(uint32_t address, const uint8_t *data, size_t length)
{
    if ((NULL == data) || (0U == length) || ((address + length) > kW25Q64SizeBytes))
    {
        set_error("bad_write");
        return false;
    }

    size_t offset = 0U;
    while (offset < length)
    {
        const uint32_t current_address = address + static_cast<uint32_t>(offset);
        const size_t page_remaining = 256U - (current_address % 256U);
        size_t chunk = length - offset;
        if (chunk > page_remaining)
        {
            chunk = page_remaining;
        }

        const fsp_err_t err = g_qspi0.p_api->write(g_qspi0.p_ctrl,
                                                   data + offset,
                                                   flash_address(current_address),
                                                   static_cast<uint32_t>(chunk));
        if (FSP_SUCCESS != err)
        {
            set_error("write_failed");
            return false;
        }

        if (!wait_ready(1000U))
        {
            return false;
        }
        offset += chunk;
    }

    return true;
}

bool ProfileStore::wait_ready(uint32_t timeout_ms)
{
    const uint32_t start = millis();
    spi_flash_status_t status;
    while ((millis() - start) < timeout_ms)
    {
        const fsp_err_t err = g_qspi0.p_api->statusGet(g_qspi0.p_ctrl, &status);
        if (FSP_SUCCESS != err)
        {
            set_error("status_failed");
            return false;
        }

        if (!status.write_in_progress)
        {
            return true;
        }
    }

    set_error("busy_timeout");
    return false;
}

void ProfileStore::set_error(const char *error)
{
    snprintf(last_error_, sizeof(last_error_), "%s", (NULL == error) ? "" : error);
}
