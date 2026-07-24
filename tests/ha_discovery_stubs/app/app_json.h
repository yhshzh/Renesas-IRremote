#ifndef TEST_APP_JSON_H_
#define TEST_APP_JSON_H_

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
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

inline const char *app_json_find_value(const char *json, const char *key)
{
    if ((NULL == json) || (NULL == key))
    {
        return NULL;
    }
    char needle[80];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    const char *value = strstr(json, needle);
    return (NULL == value) ? NULL : value + strlen(needle);
}

inline bool app_json_get_string(const char *json, const char *key, char *out, size_t out_size)
{
    const char *value = app_json_find_value(json, key);
    if ((NULL == value) || ('\"' != *value) || (NULL == out) || (0U == out_size))
    {
        return false;
    }
    value++;
    const char *end = strchr(value, '\"');
    if (NULL == end)
    {
        return false;
    }
    const size_t length = static_cast<size_t>(end - value);
    const size_t copy_length = (length < (out_size - 1U)) ? length : (out_size - 1U);
    memcpy(out, value, copy_length);
    out[copy_length] = '\0';
    return true;
}

inline bool app_json_get_float(const char *json, const char *key, float *out)
{
    const char *value = app_json_find_value(json, key);
    if ((NULL == value) || (NULL == out))
    {
        return false;
    }
    char *end = NULL;
    const float parsed = strtof(value, &end);
    if (end == value)
    {
        return false;
    }
    *out = parsed;
    return true;
}

#endif
