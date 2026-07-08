#ifndef APP_USER_CONFIG_H_
#define APP_USER_CONFIG_H_

// Copy this file to src/app/app_user_config.h and edit it for one physical board.
// The real app_user_config.h is ignored by git so WiFi/MQTT credentials do not
// get committed.

// Optional factory fallback. Leave these empty to use saved BLE/BluFi provisioning.
#define APP_WIFI_STA_SSID ""
#define APP_WIFI_STA_PASSWORD ""

#define APP_MQTT_HOST "your-mqtt-host"
#define APP_MQTT_PORT 1883
#define APP_MQTT_USERNAME "your-mqtt-username"
#define APP_MQTT_PASSWORD "your-mqtt-password"

// Keep these unique for each RA4M2 board so Home Assistant can manage multiple
// boards and their air-conditioner profiles without entity collisions.
#define APP_MQTT_CLIENT_ID "ra4m2_ir_living_room"
#define APP_MQTT_BASE_TOPIC "ra4m2_ir/living_room"
#define APP_HA_DEVICE_NAME "Living Room IR Bridge"
#define APP_HA_AC1_NAME "Living Room AC"
#define APP_HA_AC1_OBJECT_ID "ra4m2_ir_living_room_ac1"

#define APP_HA_AUTO_CONNECT_WIFI 0
#define APP_HA_AUTO_CONNECT_MQTT 1

#endif
