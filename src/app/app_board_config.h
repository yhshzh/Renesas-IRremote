#ifndef APP_BOARD_CONFIG_H_
#define APP_BOARD_CONFIG_H_

#include "bsp_api.h"

#if __has_include("app/app_user_config.h")
#include "app/app_user_config.h"
#endif

// Board pin and instance configuration. Keep board-specific hardware choices here,
// not in CMake presets.

#define APP_IR_RX_PIN BSP_IO_PORT_00_PIN_05
#define APP_IR_TX_PIN BSP_IO_PORT_01_PIN_15

#define IRREMOTE_RA4M2_DEMO_RX_PIN APP_IR_RX_PIN
#define IRREMOTE_RA4M2_DEMO_TX_PIN APP_IR_TX_PIN

#define APP_OLED_DC_PIN BSP_IO_PORT_01_PIN_13
#define APP_OLED_RESET_PIN BSP_IO_PORT_01_PIN_14
#define APP_OLED_SPI_INSTANCE g_oled_spi
#define APP_OLED_WIDTH 128
#define APP_OLED_HEIGHT 64

#define APP_KEY_SELECT_PIN BSP_IO_PORT_04_PIN_00
#define APP_KEY_CONFIRM_PIN BSP_IO_PORT_04_PIN_01
#define APP_KEY_BACK_PIN BSP_IO_PORT_04_PIN_02
#define APP_KEY_ACTIVE_LEVEL BSP_IO_LEVEL_LOW

#define APP_IR_RECV_BUFFER_SIZE 1024
#define APP_IR_RECV_TIMEOUT_MS 50

#define APP_TRANSPORT_UART_BAUD 115200
#define APP_TRANSPORT_TCP_PORT 8765
#define APP_BLE_GATT_SERVICE_INDEX 1
#define APP_BLE_GATT_WRITE_CHAR_INDEX 5
#define APP_BLE_GATT_NOTIFY_CHAR_INDEX 6
#define APP_BLE_NOTIFY_CHUNK_SIZE 20

#ifndef APP_WIFI_STA_SSID
#define APP_WIFI_STA_SSID ""
#endif

#ifndef APP_WIFI_STA_PASSWORD
#define APP_WIFI_STA_PASSWORD ""
#endif

#ifndef APP_MQTT_ENABLE
#define APP_MQTT_ENABLE 1
#endif

#ifndef APP_MQTT_HOST
#define APP_MQTT_HOST ""
#endif

#ifndef APP_MQTT_PORT
#define APP_MQTT_PORT 1883
#endif

#ifndef APP_MQTT_USERNAME
#define APP_MQTT_USERNAME ""
#endif

#ifndef APP_MQTT_PASSWORD
#define APP_MQTT_PASSWORD ""
#endif

// These identity defaults are compile-time fallbacks only. The product path uses
// app_identity.cpp to derive MQTT and Home Assistant identity from the RA4M2
// unique ID, so one firmware image can be used on multiple boards.
#ifndef APP_MQTT_CLIENT_ID
#define APP_MQTT_CLIENT_ID "ra4m2_ir_board1"
#endif

#ifndef APP_MQTT_BASE_TOPIC
#define APP_MQTT_BASE_TOPIC "ra4m2_ir/board1"
#endif

#ifndef APP_HA_DISCOVERY_PREFIX
#define APP_HA_DISCOVERY_PREFIX "homeassistant"
#endif

#ifndef APP_HA_DEVICE_NAME
#define APP_HA_DEVICE_NAME "RA4M2 红外网关 1"
#endif

#ifndef APP_HA_AC1_NAME
#define APP_HA_AC1_NAME "空调 1"
#endif

#ifndef APP_HA_AC1_OBJECT_ID
#define APP_HA_AC1_OBJECT_ID "ra4m2_ir_board1_ac1"
#endif

#ifndef APP_HA_AUTO_CONNECT_WIFI
#define APP_HA_AUTO_CONNECT_WIFI 0
#endif

#ifndef APP_HA_AUTO_CONNECT_MQTT
#define APP_HA_AUTO_CONNECT_MQTT 1
#endif

#ifndef APP_PROFILE_FLASH_ENABLE
#define APP_PROFILE_FLASH_ENABLE 1
#endif

#ifndef APP_PROFILE_FLASH_OFFSET
#define APP_PROFILE_FLASH_OFFSET 0x007FF000UL
#endif

#ifndef APP_PROFILE_SLOT_COUNT
#define APP_PROFILE_SLOT_COUNT 4U
#endif

#ifndef APP_WIFI_CONFIG_SLOT
#define APP_WIFI_CONFIG_SLOT APP_PROFILE_SLOT_COUNT
#endif

#ifndef APP_PROFILE_STORAGE_SLOT_COUNT
#define APP_PROFILE_STORAGE_SLOT_COUNT (APP_PROFILE_SLOT_COUNT + 1U)
#endif

#ifndef APP_PROFILE_FLASH_SECTOR_SIZE
#define APP_PROFILE_FLASH_SECTOR_SIZE 4096UL
#endif

#ifndef APP_PROFILE_FLASH_MAX_JSON
#define APP_PROFILE_FLASH_MAX_JSON 3072U
#endif

#endif
