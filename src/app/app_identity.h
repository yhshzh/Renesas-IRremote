#ifndef APP_IDENTITY_H_
#define APP_IDENTITY_H_

#include <stdint.h>

struct AppIdentity
{
    char short_id[9];
    char mqtt_client_id[40];
    char mqtt_base_topic[64];
    char ha_device_name[80];
    char ha_ac1_name[80];
    char ha_ac1_object_id[64];
};

void app_identity_init(void);
const AppIdentity *app_identity_get(void);

#endif
