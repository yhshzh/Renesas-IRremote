#ifndef APP_DEVICE_STORAGE_LAYOUT_H_
#define APP_DEVICE_STORAGE_LAYOUT_H_

#include <stdint.h>

#include "app/app_board_config.h"

namespace app_storage
{
static_assert(APP_DEVICE_STORAGE_COMMAND_OFFSET + APP_GENERIC_IR_COMMAND_COUNT <=
              APP_DEVICE_STORAGE_SECTORS_PER_SLOT,
              "device slot block is too small for all generic commands");
static_assert(APP_LEGACY_GENERIC_IR_COMMAND_COUNT <= APP_GENERIC_IR_COMMAND_COUNT,
              "new layout cannot hold all legacy generic commands");
static_assert(APP_STORAGE_LAYOUT_SLOT_A >= APP_LEGACY_PROFILE_STORAGE_SLOT_COUNT,
              "storage marker overlaps legacy data");
static_assert(APP_WIFI_CONFIG_SLOT_B < APP_DEVICE_STORAGE_SLOT_BASE,
              "WiFi storage overlaps device blocks");
static_assert(APP_CONTROLLER_STATE_SLOT_A > APP_WIFI_CONFIG_SLOT_B,
              "controller state overlaps WiFi storage");
static_assert(APP_CONTROLLER_STATE_SLOT_A < APP_CONTROLLER_STATE_SLOT_B,
              "controller state backup slot order is invalid");
static_assert(APP_CONTROLLER_STATE_SLOT_B < APP_DEVICE_STORAGE_SLOT_BASE,
              "controller state overlaps device blocks");
static_assert(APP_PROFILE_STORAGE_SLOT_COUNT <=
              (8UL * 1024UL * 1024UL / APP_PROFILE_FLASH_SECTOR_SIZE),
              "profile storage layout exceeds W25Q64 capacity");
static_assert((static_cast<uint64_t>(APP_PROFILE_STORAGE_SLOT_COUNT - 1U) *
               APP_PROFILE_FLASH_SECTOR_SIZE) <= APP_PROFILE_FLASH_OFFSET,
              "profile storage layout extends below flash address zero");

constexpr uint16_t device_block(uint8_t logical_slot)
{
    return static_cast<uint16_t>(APP_DEVICE_STORAGE_SLOT_BASE +
                                 (static_cast<uint16_t>(logical_slot) *
                                  APP_DEVICE_STORAGE_SECTORS_PER_SLOT));
}

constexpr uint16_t device_meta_a(uint8_t logical_slot)
{
    return static_cast<uint16_t>(device_block(logical_slot) + APP_DEVICE_STORAGE_META_A_OFFSET);
}

constexpr uint16_t device_meta_b(uint8_t logical_slot)
{
    return static_cast<uint16_t>(device_block(logical_slot) + APP_DEVICE_STORAGE_META_B_OFFSET);
}

constexpr uint16_t device_command(uint8_t logical_slot, uint8_t command_index)
{
    return static_cast<uint16_t>(device_block(logical_slot) +
                                 APP_DEVICE_STORAGE_COMMAND_OFFSET + command_index);
}

constexpr uint16_t legacy_command(uint8_t type_index, uint8_t command_index)
{
    return static_cast<uint16_t>((command_index < APP_LEGACY_GENERIC_IR_PRIMARY_COMMAND_COUNT) ?
                                 (APP_LEGACY_GENERIC_IR_COMMAND_SLOT_BASE +
                                  (static_cast<uint16_t>(type_index) *
                                   APP_LEGACY_GENERIC_IR_PRIMARY_COMMAND_COUNT) +
                                  command_index) :
                                 (APP_LEGACY_GENERIC_IR_EXTRA_COMMAND_SLOT_BASE +
                                  (static_cast<uint16_t>(type_index) *
                                   (APP_LEGACY_GENERIC_IR_COMMAND_COUNT -
                                    APP_LEGACY_GENERIC_IR_PRIMARY_COMMAND_COUNT)) +
                                  (command_index - APP_LEGACY_GENERIC_IR_PRIMARY_COMMAND_COUNT)));
}

static_assert(device_meta_a(0U) == 128U, "first device slot address changed unexpectedly");
static_assert(device_command(19U, 29U) == 767U, "last device command must fit sector 767");
}

#endif
