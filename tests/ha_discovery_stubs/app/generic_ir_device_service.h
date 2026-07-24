#ifndef TEST_GENERIC_IR_DEVICE_SERVICE_H_
#define TEST_GENERIC_IR_DEVICE_SERVICE_H_

#include <stdint.h>
#include <string.h>

#include "app/app_board_config.h"

enum class GenericIrCommand : uint8_t
{
    Power = 0,
    Mute,
    VolumeUp,
    VolumeDown,
    ChannelUp,
    ChannelDown,
    Up,
    Down,
    Ok,
    Back,
    Button11,
    Button12,
    Button13,
    Button14,
    Button15,
    Button16,
    Button17,
    Button18,
    Button19,
    Button20,
    Button21,
    Button22,
    Button23,
    Button24,
    Button25,
    Button26,
    Button27,
    Button28,
    Button29,
    Button30,
    Count,
};

struct GenericIrDeviceStatus
{
    char type[16];
    char type_label[16];
    char device_name[24];
    bool learning;
    char learning_key[20];
    char last_key[20];
    uint8_t learned_count;
    bool command_valid[APP_GENERIC_IR_COMMAND_COUNT];
    char command_names[APP_GENERIC_IR_COMMAND_COUNT][24];
    char command_protocols[APP_GENERIC_IR_COMMAND_COUNT][24];
};

class GenericIrDeviceService
{
public:
    static const char *command_key(GenericIrCommand command)
    {
        static const char *keys[] = {"power", "mute", "volume_up", "volume_down", "channel_up",
                                     "channel_down", "up", "down", "ok", "back", "button_11",
                                     "button_12", "button_13", "button_14", "button_15", "button_16",
                                     "button_17", "button_18", "button_19", "button_20", "button_21",
                                     "button_22", "button_23", "button_24", "button_25", "button_26",
                                     "button_27", "button_28", "button_29", "button_30"};
        const uint8_t index = static_cast<uint8_t>(command);
        return (index < APP_GENERIC_IR_COMMAND_COUNT) ? keys[index] : "";
    }

    static const char *command_label(GenericIrCommand command)
    {
        static const char *labels[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
                                       "11", "12", "13", "14", "15", "16", "17", "18", "19", "20",
                                       "21", "22", "23", "24", "25", "26", "27", "28", "29", "30"};
        const uint8_t index = static_cast<uint8_t>(command);
        return (index < APP_GENERIC_IR_COMMAND_COUNT) ? labels[index] : "";
    }

    static bool parse_command(const char *key, GenericIrCommand *out)
    {
        if ((NULL == key) || (NULL == out)) { return false; }
        for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
        {
            if (0 == strcmp(key, command_key(static_cast<GenericIrCommand>(i))))
            {
                *out = static_cast<GenericIrCommand>(i);
                return true;
            }
        }
        return false;
    }
};

#endif
