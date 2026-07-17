#include "app/generic_ir_device_service.h"

#include <stdio.h>
#include <string.h>

#include "app/app_json.h"

namespace
{
static_assert(APP_GENERIC_IR_COMMAND_COUNT == static_cast<uint8_t>(GenericIrCommand::Count),
              "APP_GENERIC_IR_COMMAND_COUNT must match GenericIrCommand::Count");
static_assert(APP_GENERIC_IR_DEVICE_TYPE_COUNT == 5U,
              "APP_GENERIC_IR_DEVICE_TYPE_COUNT must match the built-in device type list");

const char *const kDeviceTypes[] = {
    "tv",
    "set_top_box",
    "audio",
    "fan",
    "other",
};

const char *const kCommandKeys[] = {
    "power",
    "mute",
    "volume_up",
    "volume_down",
    "channel_up",
    "channel_down",
    "up",
    "down",
    "ok",
    "back",
    "button_11",
    "button_12",
    "button_13",
    "button_14",
    "button_15",
    "button_16",
    "button_17",
    "button_18",
    "button_19",
    "button_20",
};

const char *const kCommandLabels[] = {
    "1",
    "2",
    "3",
    "4",
    "5",
    "6",
    "7",
    "8",
    "9",
    "10",
    "11",
    "12",
    "13",
    "14",
    "15",
    "16",
    "17",
    "18",
    "19",
    "20",
};

static_assert((sizeof(kCommandKeys) / sizeof(kCommandKeys[0])) == APP_GENERIC_IR_COMMAND_COUNT,
              "generic command keys must match APP_GENERIC_IR_COMMAND_COUNT");
static_assert((sizeof(kCommandLabels) / sizeof(kCommandLabels[0])) == APP_GENERIC_IR_COMMAND_COUNT,
              "generic command labels must match APP_GENERIC_IR_COMMAND_COUNT");

char g_generic_profile_buffer[APP_PROFILE_FLASH_MAX_JSON + 1U];

void set_error(char *error, size_t error_size, const char *message)
{
    if ((NULL != error) && (error_size > 0U))
    {
        snprintf(error, error_size, "%s", (NULL == message) ? "" : message);
    }
}

const char *normalize_type(const char *type)
{
    if (NULL == type)
    {
        return NULL;
    }
    if ((0 == strcmp(type, "tv")) || (0 == strcmp(type, "电视")))
    {
        return "tv";
    }
    if ((0 == strcmp(type, "set_top_box")) || (0 == strcmp(type, "机顶盒")))
    {
        return "set_top_box";
    }
    if ((0 == strcmp(type, "audio")) || (0 == strcmp(type, "音响")))
    {
        return "audio";
    }
    if ((0 == strcmp(type, "fan")) || (0 == strcmp(type, "风扇")))
    {
        return "fan";
    }
    if ((0 == strcmp(type, "other")) || (0 == strcmp(type, "其他")))
    {
        return "other";
    }
    return NULL;
}

bool normalize_button_name(const char *name, char *out, size_t out_size)
{
    if ((NULL == name) || (NULL == out) || (out_size < 2U))
    {
        return false;
    }

    while ((' ' == *name) || ('\t' == *name) || ('\r' == *name) || ('\n' == *name))
    {
        name++;
    }
    size_t length = strlen(name);
    while ((length > 0U) &&
           ((' ' == name[length - 1U]) || ('\t' == name[length - 1U]) ||
            ('\r' == name[length - 1U]) || ('\n' == name[length - 1U])))
    {
        length--;
    }
    if ((0U == length) || (length >= out_size))
    {
        return false;
    }

    memcpy(out, name, length);
    out[length] = '\0';
    return true;
}
}

GenericIrDeviceService::GenericIrDeviceService() :
    type_(),
    device_name_(),
    learning_command_(-1),
    last_key_(),
    command_valid_(),
    command_names_(),
    command_protocols_()
{
    snprintf(type_, sizeof(type_), "%s", "tv");
    snprintf(device_name_, sizeof(device_name_), "%s", "电视");
}

void GenericIrDeviceService::begin(ProfileStore &store)
{
    if (store.load_slot(APP_GENERIC_IR_META_SLOT,
                        g_generic_profile_buffer,
                        sizeof(g_generic_profile_buffer)))
    {
        char kind[24] = {};
        char type[24] = {};
        if (app_json_get_string(g_generic_profile_buffer, "kind", kind, sizeof(kind)) &&
            (0 == strcmp(kind, "generic_device")) &&
            app_json_get_string(g_generic_profile_buffer, "type", type, sizeof(type)))
        {
            const char *normalized = normalize_type(type);
            if (NULL != normalized)
            {
                snprintf(type_, sizeof(type_), "%s", normalized);
            }
        }
    }

    refresh_commands(store);
}

bool GenericIrDeviceService::set_type(const char *type, ProfileStore &store)
{
    const char *normalized = normalize_type(type);
    if (NULL == normalized)
    {
        return false;
    }

    if (0 == strcmp(type_, normalized))
    {
        return true;
    }

    char previous_type[sizeof(type_)];
    snprintf(previous_type, sizeof(previous_type), "%s", type_);
    snprintf(type_, sizeof(type_), "%s", normalized);
    if (!save_meta(store))
    {
        snprintf(type_, sizeof(type_), "%s", previous_type);
        return false;
    }
    refresh_commands(store);
    return true;
}

void GenericIrDeviceService::cycle_type(ProfileStore &store)
{
    size_t next = 0U;
    for (size_t i = 0U; i < (sizeof(kDeviceTypes) / sizeof(kDeviceTypes[0])); i++)
    {
        if (0 == strcmp(type_, kDeviceTypes[i]))
        {
            next = (i + 1U) % (sizeof(kDeviceTypes) / sizeof(kDeviceTypes[0]));
            break;
        }
    }
    (void) set_type(kDeviceTypes[next], store);
}

bool GenericIrDeviceService::start_learning(GenericIrCommand command, AirconIrService &ir)
{
    const uint8_t index = command_index(command);
    if (index >= APP_GENERIC_IR_COMMAND_COUNT)
    {
        return false;
    }

    learning_command_ = static_cast<int8_t>(index);
    ir.start_command_learning();
    return true;
}

void GenericIrDeviceService::stop_learning(AirconIrService &ir)
{
    if (learning_command_ >= 0)
    {
        ir.stop_learning();
        ir.clear_command_capture();
        learning_command_ = -1;
    }
}

bool GenericIrDeviceService::handle_capture(AirconIrService &ir,
                                            ProfileStore &store,
                                            char *error,
                                            size_t error_size)
{
    if ((learning_command_ < 0) || !ir.command_capture_ready())
    {
        set_error(error, error_size, "no_device_learning");
        return false;
    }

    const GenericIrCommand command = static_cast<GenericIrCommand>(learning_command_);
    learning_command_ = -1;
    if (!ir.command_profile_json(command_key(command),
                                 g_generic_profile_buffer,
                                 sizeof(g_generic_profile_buffer),
                                 error,
                                 error_size))
    {
        ir.clear_command_capture();
        return false;
    }

    if (!store.save_slot(command_slot(command), g_generic_profile_buffer))
    {
        ir.clear_command_capture();
        set_error(error, error_size, "command_save_failed");
        return false;
    }

    update_command_summary(command, g_generic_profile_buffer);
    const uint8_t index = command_index(command);
    if ('\0' == command_names_[index][0])
    {
        snprintf(command_names_[index], sizeof(command_names_[index]), "%u", static_cast<unsigned int>(index + 1U));
        (void) save_names(store);
    }
    snprintf(last_key_, sizeof(last_key_), "%s", command_key(command));
    ir.clear_command_capture();
    set_error(error, error_size, "");
    return true;
}

bool GenericIrDeviceService::send(GenericIrCommand command,
                                  AirconIrService &ir,
                                  ProfileStore &store,
                                  char *error,
                                  size_t error_size)
{
    const uint8_t index = command_index(command);
    if ((index >= APP_GENERIC_IR_COMMAND_COUNT) || !command_valid_[index])
    {
        set_error(error, error_size, "command_not_learned");
        return false;
    }

    if (!store.load_slot(command_slot(command),
                         g_generic_profile_buffer,
                         sizeof(g_generic_profile_buffer)))
    {
        set_error(error, error_size, "command_load_failed");
        return false;
    }

    if (!ir.send_command_json(g_generic_profile_buffer, error, error_size))
    {
        return false;
    }

    snprintf(last_key_, sizeof(last_key_), "%s", command_key(command));
    return true;
}

bool GenericIrDeviceService::clear(GenericIrCommand command, ProfileStore &store)
{
    const uint8_t index = command_index(command);
    if (index >= APP_GENERIC_IR_COMMAND_COUNT)
    {
        return false;
    }

    snprintf(g_generic_profile_buffer,
             sizeof(g_generic_profile_buffer),
             "{\"kind\":\"ir_command\",\"version\":1,\"valid\":false,\"key\":\"%s\"}",
             command_key(command));
    if (!store.save_slot(command_slot(command), g_generic_profile_buffer))
    {
        return false;
    }

    command_valid_[index] = false;
    command_names_[index][0] = '\0';
    command_protocols_[index][0] = '\0';
    return save_names(store);
}

bool GenericIrDeviceService::rename(GenericIrCommand command, const char *name, ProfileStore &store)
{
    const uint8_t index = command_index(command);
    if ((index >= APP_GENERIC_IR_COMMAND_COUNT) || !command_valid_[index])
    {
        return false;
    }

    char normalized[sizeof(command_names_[0])];
    if (!normalize_button_name(name, normalized, sizeof(normalized)))
    {
        return false;
    }

    char previous[sizeof(command_names_[0])];
    snprintf(previous, sizeof(previous), "%s", command_names_[index]);
    snprintf(command_names_[index], sizeof(command_names_[index]), "%s", normalized);
    if (!save_names(store))
    {
        snprintf(command_names_[index], sizeof(command_names_[index]), "%s", previous);
        return false;
    }
    return true;
}

bool GenericIrDeviceService::rename_device(const char *name, ProfileStore &store)
{
    char normalized[sizeof(device_name_)];
    if (!normalize_button_name(name, normalized, sizeof(normalized)))
    {
        return false;
    }

    char previous[sizeof(device_name_)];
    snprintf(previous, sizeof(previous), "%s", device_name_);
    snprintf(device_name_, sizeof(device_name_), "%s", normalized);
    if (!save_names(store))
    {
        snprintf(device_name_, sizeof(device_name_), "%s", previous);
        return false;
    }
    return true;
}

bool GenericIrDeviceService::save_to_slot(uint8_t slot, ProfileStore &store)
{
    if (slot >= APP_PROFILE_SLOT_COUNT)
    {
        return false;
    }

    char escaped_device_name[64];
    app_json_escape(device_name_, escaped_device_name, sizeof(escaped_device_name));
    snprintf(g_generic_profile_buffer,
             sizeof(g_generic_profile_buffer),
             "{\"kind\":\"generic_device\",\"version\":2,\"valid\":true,"
             "\"type\":\"%s\",\"device_name\":\"%s\"}",
             type_,
             escaped_device_name);
    return store.save_slot(slot, g_generic_profile_buffer);
}

bool GenericIrDeviceService::next_unlearned(GenericIrCommand *out) const
{
    if (NULL == out)
    {
        return false;
    }
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (!command_valid_[i])
        {
            *out = static_cast<GenericIrCommand>(i);
            return true;
        }
    }
    return false;
}

bool GenericIrDeviceService::is_learning() const
{
    return learning_command_ >= 0;
}

GenericIrCommand GenericIrDeviceService::learning_command() const
{
    return (learning_command_ >= 0) ?
           static_cast<GenericIrCommand>(learning_command_) : GenericIrCommand::Count;
}

const char *GenericIrDeviceService::button_name(GenericIrCommand command) const
{
    const uint8_t index = command_index(command);
    return (index < APP_GENERIC_IR_COMMAND_COUNT) ? command_names_[index] : "";
}

const char *GenericIrDeviceService::device_name() const
{
    return device_name_;
}

void GenericIrDeviceService::status(GenericIrDeviceStatus *out) const
{
    if (NULL == out)
    {
        return;
    }

    memset(out, 0, sizeof(*out));
    snprintf(out->type, sizeof(out->type), "%s", type_);
    snprintf(out->type_label, sizeof(out->type_label), "%s", type_label(type_));
    snprintf(out->device_name, sizeof(out->device_name), "%s", device_name_);
    out->learning = is_learning();
    if (out->learning)
    {
        snprintf(out->learning_key,
                 sizeof(out->learning_key),
                 "%s",
                 command_key(static_cast<GenericIrCommand>(learning_command_)));
    }
    snprintf(out->last_key, sizeof(out->last_key), "%s", last_key_);

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        out->command_valid[i] = command_valid_[i];
        if (command_valid_[i])
        {
            out->learned_count++;
        }
        snprintf(out->command_names[i],
                 sizeof(out->command_names[i]),
                 "%s",
                 command_names_[i]);
        snprintf(out->command_protocols[i],
                 sizeof(out->command_protocols[i]),
                 "%s",
                 command_protocols_[i]);
    }
}

void GenericIrDeviceService::state_json(char *out, size_t out_size) const
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    uint32_t mask = 0U;
    uint8_t count = 0U;
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (command_valid_[i])
        {
            mask |= (1UL << i);
            count++;
        }
    }

    const char *learning_key = (learning_command_ >= 0) ?
                               command_key(static_cast<GenericIrCommand>(learning_command_)) : "";
    char escaped_device_name[64];
    app_json_escape(device_name_, escaped_device_name, sizeof(escaped_device_name));
    snprintf(out,
             out_size,
             "{\"type\":\"%s\",\"type_label\":\"%s\",\"device_name\":\"%s\",\"learning\":%s,"
             "\"learning_key\":\"%s\",\"last_key\":\"%s\","
             "\"learned_count\":%u,\"learned_mask\":%lu}",
             type_,
             type_label(type_),
             escaped_device_name,
             is_learning() ? "true" : "false",
             learning_key,
             last_key_,
             static_cast<unsigned int>(count),
             static_cast<unsigned long>(mask));
}

const char *GenericIrDeviceService::command_key(GenericIrCommand command)
{
    const uint8_t index = command_index(command);
    return (index < APP_GENERIC_IR_COMMAND_COUNT) ? kCommandKeys[index] : "";
}

const char *GenericIrDeviceService::command_label(GenericIrCommand command)
{
    const uint8_t index = command_index(command);
    return (index < APP_GENERIC_IR_COMMAND_COUNT) ? kCommandLabels[index] : "";
}

bool GenericIrDeviceService::parse_command(const char *key, GenericIrCommand *out)
{
    if ((NULL == key) || (NULL == out))
    {
        return false;
    }

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (0 == strcmp(key, kCommandKeys[i]))
        {
            *out = static_cast<GenericIrCommand>(i);
            return true;
        }
    }
    return false;
}

const char *GenericIrDeviceService::type_label(const char *type)
{
    if (0 == strcmp(type, "tv"))
    {
        return "电视";
    }
    if (0 == strcmp(type, "set_top_box"))
    {
        return "机顶盒";
    }
    if (0 == strcmp(type, "audio"))
    {
        return "音响";
    }
    if (0 == strcmp(type, "fan"))
    {
        return "风扇";
    }
    return "其他";
}

bool GenericIrDeviceService::save_meta(ProfileStore &store)
{
    snprintf(g_generic_profile_buffer,
             sizeof(g_generic_profile_buffer),
             "{\"kind\":\"generic_device\",\"version\":1,\"type\":\"%s\"}",
             type_);
    return store.save_slot(APP_GENERIC_IR_META_SLOT, g_generic_profile_buffer);
}

bool GenericIrDeviceService::save_names(ProfileStore &store)
{
    char escaped_device_name[64];
    app_json_escape(device_name_, escaped_device_name, sizeof(escaped_device_name));
    size_t offset = static_cast<size_t>(snprintf(g_generic_profile_buffer,
                                                 sizeof(g_generic_profile_buffer),
                                                 "{\"kind\":\"generic_button_names\",\"version\":1,"
                                                 "\"type\":\"%s\",\"device_name\":\"%s\"",
                                                 type_,
                                                 escaped_device_name));
    if (offset >= sizeof(g_generic_profile_buffer))
    {
        return false;
    }

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if ('\0' == command_names_[i][0])
        {
            continue;
        }
        char escaped[64];
        app_json_escape(command_names_[i], escaped, sizeof(escaped));
        const int written = snprintf(g_generic_profile_buffer + offset,
                                     sizeof(g_generic_profile_buffer) - offset,
                                     ",\"button_%u\":\"%s\"",
                                     static_cast<unsigned int>(i + 1U),
                                     escaped);
        if ((written < 0) || (static_cast<size_t>(written) >= (sizeof(g_generic_profile_buffer) - offset)))
        {
            return false;
        }
        offset += static_cast<size_t>(written);
    }

    if ((offset + 2U) > sizeof(g_generic_profile_buffer))
    {
        return false;
    }
    g_generic_profile_buffer[offset++] = '}';
    g_generic_profile_buffer[offset] = '\0';
    const uint8_t slot = static_cast<uint8_t>(APP_GENERIC_IR_NAME_SLOT_BASE + type_index());
    return store.save_slot(slot, g_generic_profile_buffer);
}

void GenericIrDeviceService::load_names(ProfileStore &store)
{
    snprintf(device_name_, sizeof(device_name_), "%s", type_label(type_));
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        command_names_[i][0] = '\0';
        if (command_valid_[i])
        {
            snprintf(command_names_[i], sizeof(command_names_[i]), "%u", static_cast<unsigned int>(i + 1U));
        }
    }

    const uint8_t slot = static_cast<uint8_t>(APP_GENERIC_IR_NAME_SLOT_BASE + type_index());
    if (!store.load_slot(slot, g_generic_profile_buffer, sizeof(g_generic_profile_buffer)))
    {
        return;
    }

    char kind[32] = {};
    char stored_type[24] = {};
    if (!app_json_get_string(g_generic_profile_buffer, "kind", kind, sizeof(kind)) ||
        (0 != strcmp(kind, "generic_button_names")) ||
        !app_json_get_string(g_generic_profile_buffer, "type", stored_type, sizeof(stored_type)) ||
        (0 != strcmp(stored_type, type_)))
    {
        return;
    }

    char stored_device_name[sizeof(device_name_)];
    if (app_json_get_string(g_generic_profile_buffer,
                            "device_name",
                            stored_device_name,
                            sizeof(stored_device_name)) &&
        ('\0' != stored_device_name[0]))
    {
        snprintf(device_name_, sizeof(device_name_), "%s", stored_device_name);
    }

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (!command_valid_[i])
        {
            continue;
        }
        char key[20];
        char stored_name[sizeof(command_names_[0])];
        snprintf(key, sizeof(key), "button_%u", static_cast<unsigned int>(i + 1U));
        if (app_json_get_string(g_generic_profile_buffer, key, stored_name, sizeof(stored_name)) &&
            ('\0' != stored_name[0]))
        {
            snprintf(command_names_[i], sizeof(command_names_[i]), "%s", stored_name);
        }
    }
}

void GenericIrDeviceService::refresh_commands(ProfileStore &store)
{
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        const GenericIrCommand command = static_cast<GenericIrCommand>(i);
        if (store.load_slot(command_slot(command),
                            g_generic_profile_buffer,
                            sizeof(g_generic_profile_buffer)))
        {
            update_command_summary(command, g_generic_profile_buffer);
        }
        else
        {
            command_valid_[i] = false;
            command_protocols_[i][0] = '\0';
        }
    }
    load_names(store);
}

void GenericIrDeviceService::update_command_summary(GenericIrCommand command, const char *json)
{
    const uint8_t index = command_index(command);
    if ((index >= APP_GENERIC_IR_COMMAND_COUNT) || (NULL == json))
    {
        return;
    }

    char kind[24] = {};
    char key[24] = {};
    bool valid = false;
    if (!app_json_get_string(json, "kind", kind, sizeof(kind)) ||
        (0 != strcmp(kind, "ir_command")) ||
        !app_json_get_string(json, "key", key, sizeof(key)) ||
        (0 != strcmp(key, command_key(command))) ||
        !app_json_get_bool(json, "valid", &valid) ||
        !valid)
    {
        command_valid_[index] = false;
        command_protocols_[index][0] = '\0';
        return;
    }

    command_valid_[index] = true;
    if (!app_json_get_string(json,
                             "protocol",
                             command_protocols_[index],
                             sizeof(command_protocols_[index])))
    {
        snprintf(command_protocols_[index], sizeof(command_protocols_[index]), "%s", "RAW");
    }
}

uint8_t GenericIrDeviceService::command_index(GenericIrCommand command)
{
    return static_cast<uint8_t>(command);
}

uint8_t GenericIrDeviceService::command_slot(GenericIrCommand command) const
{
    const uint8_t index = command_index(command);
    if (index < APP_GENERIC_IR_LEGACY_COMMAND_COUNT)
    {
        return static_cast<uint8_t>(APP_GENERIC_IR_COMMAND_SLOT_BASE +
                                    (type_index() * APP_GENERIC_IR_LEGACY_COMMAND_COUNT) +
                                    index);
    }

    return static_cast<uint8_t>(APP_GENERIC_IR_EXTRA_COMMAND_SLOT_BASE +
                                (type_index() *
                                 (APP_GENERIC_IR_COMMAND_COUNT - APP_GENERIC_IR_LEGACY_COMMAND_COUNT)) +
                                (index - APP_GENERIC_IR_LEGACY_COMMAND_COUNT));
}

uint8_t GenericIrDeviceService::type_index() const
{
    for (uint8_t i = 0U; i < APP_GENERIC_IR_DEVICE_TYPE_COUNT; i++)
    {
        if (0 == strcmp(type_, kDeviceTypes[i]))
        {
            return i;
        }
    }
    return 0U;
}
