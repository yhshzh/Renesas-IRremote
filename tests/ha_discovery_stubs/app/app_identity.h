#ifndef TEST_APP_IDENTITY_H_
#define TEST_APP_IDENTITY_H_

struct AppIdentity
{
    char short_id[9];
    char mqtt_client_id[40];
    char mqtt_base_topic[64];
    char ha_device_name[80];
    char ha_ac1_name[80];
    char ha_ac1_object_id[64];
};

inline const AppIdentity *app_identity_get(void)
{
    static AppIdentity identity = {
        "84ffc3c2",
        "ra4m2_ir_84ffc3c2",
        "ra4m2_ir/84ffc3c2",
        "ra4m2_ir_84ffc3c2",
        "ac1",
        "ra4m2_ir_84ffc3c2_ac1",
    };
    return &identity;
}

#endif
