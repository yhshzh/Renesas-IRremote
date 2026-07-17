#ifndef TEST_APP_JSON_H_
#define TEST_APP_JSON_H_

#include <stddef.h>
#include <stdio.h>
#include <string.h>

inline void app_json_escape(const char *input, char *out, size_t out_size)
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }
    size_t offset = 0U;
    for (const char *p = (NULL == input) ? "" : input; ('\0' != *p) && ((offset + 1U) < out_size); p++)
    {
        if ((('"' == *p) || ('\\' == *p)) && ((offset + 2U) < out_size))
        {
            out[offset++] = '\\';
        }
        out[offset++] = *p;
    }
    out[offset] = '\0';
}

inline bool app_json_get_bool(const char *json, const char *key, bool *out)
{
    if ((NULL == json) || (NULL == key) || (NULL == out))
    {
        return false;
    }
    char needle[80];
    snprintf(needle, sizeof(needle), "\"%s\":true", key);
    if (NULL != strstr(json, needle))
    {
        *out = true;
        return true;
    }
    snprintf(needle, sizeof(needle), "\"%s\":false", key);
    if (NULL != strstr(json, needle))
    {
        *out = false;
        return true;
    }
    return false;
}

#endif
