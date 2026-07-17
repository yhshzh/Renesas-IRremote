#ifndef APP_USER_CONFIG_H_
#define APP_USER_CONFIG_H_

// Copy this file to src/app/app_user_config.h and edit it for your deployment.
// The real app_user_config.h is ignored by git so WiFi/MQTT credentials do not
// get committed.

// Optional factory fallback. Leave these empty to use saved BLE/BluFi provisioning.
#define APP_WIFI_STA_SSID ""
#define APP_WIFI_STA_PASSWORD ""

#define APP_MQTT_HOST "your-mqtt-host"
#define APP_MQTT_PORT 1883
#define APP_MQTT_USERNAME "your-mqtt-username"
#define APP_MQTT_PASSWORD "your-mqtt-password"

// MQTT client id, base topic, Home Assistant object id, and default names are
// generated from the RA4M2 unique ID so one firmware image can be flashed to
// multiple boards. Rename the discovered devices and entities in Home Assistant.

#define APP_HA_AUTO_CONNECT_WIFI 0
#define APP_HA_AUTO_CONNECT_MQTT 1

#endif
