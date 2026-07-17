#include "app/app_identity.h"

#include <stdio.h>
#include <string.h>

#include "app/app_board_config.h"

namespace
{
AppIdentity g_identity;
bool g_identity_ready = false;

uint32_t fnv1a_update(uint32_t hash, const uint8_t *data, size_t length)
{
    for (size_t i = 0U; i < length; i++)
    {
        hash ^= data[i];
        hash *= 16777619UL;
    }
    return hash;
}

uint32_t make_device_hash()
{
    const bsp_unique_id_t *unique_id = R_BSP_UniqueIdGet();
    uint32_t hash = 2166136261UL;
    if (NULL != unique_id)
    {
        hash = fnv1a_update(hash, unique_id->unique_id_bytes, sizeof(unique_id->unique_id_bytes));
    }

    if ((0UL == hash) || (2166136261UL == hash))
    {
        hash ^= SCB->CPUID;
        hash *= 16777619UL;
    }
    return hash;
}

}

void app_identity_init(void)
{
    if (g_identity_ready)
    {
        return;
    }

    memset(&g_identity, 0, sizeof(g_identity));
    const uint32_t device_hash = make_device_hash();
    snprintf(g_identity.short_id, sizeof(g_identity.short_id), "%08lx", static_cast<unsigned long>(device_hash));

    snprintf(g_identity.mqtt_client_id,
             sizeof(g_identity.mqtt_client_id),
             "ra4m2_ir_%s",
             g_identity.short_id);
    snprintf(g_identity.mqtt_base_topic,
             sizeof(g_identity.mqtt_base_topic),
             "ra4m2_ir/%s",
             g_identity.short_id);
    snprintf(g_identity.ha_device_name,
             sizeof(g_identity.ha_device_name),
             "ra4m2_ir_%s",
             g_identity.short_id);
    snprintf(g_identity.ha_ac1_name,
             sizeof(g_identity.ha_ac1_name),
             "ac1");
    snprintf(g_identity.ha_ac1_object_id,
             sizeof(g_identity.ha_ac1_object_id),
             "ra4m2_ir_%s_ac1",
             g_identity.short_id);

    g_identity_ready = true;
}

const AppIdentity *app_identity_get(void)
{
    app_identity_init();
    return &g_identity;
}
