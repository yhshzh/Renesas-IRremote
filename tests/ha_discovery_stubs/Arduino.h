#ifndef TEST_ARDUINO_H_
#define TEST_ARDUINO_H_

#include <stdint.h>
#include <string.h>
#include <strings.h>

inline uint32_t millis(void)
{
    static uint32_t value = 1000U;
    return value++;
}

inline int irremote_ra_strcasecmp(const char *left, const char *right)
{
    return strcasecmp((NULL == left) ? "" : left, (NULL == right) ? "" : right);
}

#endif
