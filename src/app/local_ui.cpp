#include "app/local_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "Arduino.h"
#include "app/app_board_config.h"
#include "app/astra_ui_port.h"
#include "astra/config/config.h"
#include "astra/ui/item/camera/camera.h"
#include "astra/ui/item/menu/menu.h"
#include "astra/ui/item/selector/selector.h"
#include "hal/hal.h"

namespace
{
constexpr uint32_t kButtonPollMs = 2U;
constexpr uint32_t kUiFrameMs = 16U;
constexpr uint32_t kNoticeMs = 1400U;
constexpr uint8_t kDefaultSlotCount = APP_PROFILE_SLOT_COUNT;
constexpr uint8_t kIconWidth = 30U;
constexpr uint8_t kIconHeight = 30U;
constexpr uint8_t kIconStride = (kIconWidth + 7U) / 8U;
constexpr float kControlOptionAnimationSpeed = 88.0f;
constexpr float kSlotPageAnimationSpeed = 84.0f;

AirconStatus g_air_status;
TransportStatus g_transport_status;
HomeAssistantStatus g_ha_status;
GenericIrDeviceStatus g_generic_status;
LocalUiEvent g_pending_event = {LocalUiAction::None, 0U};
uint8_t g_active_slot = 0U;
uint8_t g_slot_count = kDefaultSlotCount;
uint32_t g_notice_until_ms = 0U;
char g_notice_text[48] = {};
bool g_render_requested = true;
bool g_pages_built = false;
bool g_control_option_animation_ready = false;
float g_control_option_box_x = 14.0f;
float g_control_option_box_width = 100.0f;
bool g_slot_confirm_ready = false;
uint8_t g_slot_confirm_index = 0U;
bool g_type_confirm_ready = false;
uint8_t g_type_confirm_index = 0U;
float g_slot_scroll_y = 0.0f;
std::vector<float> g_camera_position(2U, 0.0f);

struct SlotSummary
{
    bool valid;
    bool generic;
    char protocol[24];
};

SlotSummary g_slot_summaries[kDefaultSlotCount] = {};

astra::Tile g_main_page("主菜单");
astra::List g_control_page("空调");
astra::List g_device_page("设备");
astra::List g_slot_page("槽位");
astra::List g_network_page("状态");
astra::List g_more_page("更多");

astra::List g_status_item("状态");
astra::List g_power_item("电源");
astra::List g_temp_up_item("温度 +");
astra::List g_temp_down_item("温度 -");
astra::List g_mode_item("模式");
astra::List g_fan_item("风速");
astra::List g_swing_v_item("上下摆风");
astra::List g_swing_h_item("左右摆风");
astra::List g_sync_item("同步状态");
astra::List g_control_back_item("返回");

astra::List g_device_type_item("设备类型");
astra::List g_device_name_item("设备名称");
astra::List g_device_learn_item("新增按键");
astra::List g_device_power_item("电源");
astra::List g_device_mute_item("静音");
astra::List g_device_volume_up_item("音量+");
astra::List g_device_volume_down_item("音量-");
astra::List g_device_channel_up_item("频道+");
astra::List g_device_channel_down_item("频道-");
astra::List g_device_up_item("上");
astra::List g_device_down_item("下");
astra::List g_device_ok_item("确认");
astra::List g_device_back_command_item("返回键");
astra::List g_device_button_11_item("11");
astra::List g_device_button_12_item("12");
astra::List g_device_button_13_item("13");
astra::List g_device_button_14_item("14");
astra::List g_device_button_15_item("15");
astra::List g_device_button_16_item("16");
astra::List g_device_button_17_item("17");
astra::List g_device_button_18_item("18");
astra::List g_device_button_19_item("19");
astra::List g_device_button_20_item("20");
astra::List g_device_button_21_item("21");
astra::List g_device_button_22_item("22");
astra::List g_device_button_23_item("23");
astra::List g_device_button_24_item("24");
astra::List g_device_button_25_item("25");
astra::List g_device_button_26_item("26");
astra::List g_device_button_27_item("27");
astra::List g_device_button_28_item("28");
astra::List g_device_button_29_item("29");
astra::List g_device_button_30_item("30");
astra::List g_device_page_back_item("返回");

astra::List *const g_device_command_items[APP_GENERIC_IR_COMMAND_COUNT] = {
    &g_device_power_item,
    &g_device_mute_item,
    &g_device_volume_up_item,
    &g_device_volume_down_item,
    &g_device_channel_up_item,
    &g_device_channel_down_item,
    &g_device_up_item,
    &g_device_down_item,
    &g_device_ok_item,
    &g_device_back_command_item,
    &g_device_button_11_item,
    &g_device_button_12_item,
    &g_device_button_13_item,
    &g_device_button_14_item,
    &g_device_button_15_item,
    &g_device_button_16_item,
    &g_device_button_17_item,
    &g_device_button_18_item,
    &g_device_button_19_item,
    &g_device_button_20_item,
    &g_device_button_21_item,
    &g_device_button_22_item,
    &g_device_button_23_item,
    &g_device_button_24_item,
    &g_device_button_25_item,
    &g_device_button_26_item,
    &g_device_button_27_item,
    &g_device_button_28_item,
    &g_device_button_29_item,
    &g_device_button_30_item,
};

astra::List g_slot_status_item("当前槽位");
astra::List g_slot_next_item("下个槽位");
astra::List g_slot_prev_item("上个槽位");
astra::List g_slot_reload_item("加载槽位");
astra::List g_slot_sync_item("同步状态");
astra::List g_slot_back_item("返回");
astra::List g_slot_items[APP_PROFILE_SLOT_COUNT];

astra::List g_slot_type_page("设备类型");
astra::List g_slot_type_aircon_item("空调");
astra::List g_slot_type_tv_item("电视");
astra::List g_slot_type_stb_item("机顶盒");
astra::List g_slot_type_audio_item("音响");
astra::List g_slot_type_fan_item("风扇");
astra::List g_slot_type_other_item("其他");
astra::List g_slot_type_back_item("返回");

astra::List *const g_slot_type_items[] = {
    &g_slot_type_aircon_item,
    &g_slot_type_tv_item,
    &g_slot_type_stb_item,
    &g_slot_type_audio_item,
    &g_slot_type_fan_item,
    &g_slot_type_other_item,
};

astra::List g_wifi_item("WiFi");
astra::List g_mqtt_item("MQTT");
astra::List g_ha_item("Home Assistant");
astra::List g_ble_item("BLE");
astra::List g_provision_item("配网");

astra::List g_turbo_item("强劲");
astra::List g_quiet_item("静音");
astra::List g_econo_item("节能");
astra::List g_light_item("灯光");
astra::List g_filter_item("滤网");
astra::List g_clean_item("清洁");
astra::List g_beep_item("蜂鸣");
astra::List g_ifeel_item("体感");
astra::List g_more_back_item("返回");

astra::Camera g_camera(0.0f, 0.0f);
astra::Selector g_selector;
astra::Menu *g_current_page = &g_main_page;

struct ActionBinding
{
    astra::Menu *item;
    LocalUiAction action;
};

const ActionBinding g_actions[] =
{
    {&g_power_item, LocalUiAction::PowerToggle},
    {&g_temp_up_item, LocalUiAction::TempUp},
    {&g_temp_down_item, LocalUiAction::TempDown},
    {&g_mode_item, LocalUiAction::ModeNext},
    {&g_fan_item, LocalUiAction::FanNext},
    {&g_swing_v_item, LocalUiAction::SwingVNext},
    {&g_swing_h_item, LocalUiAction::SwingHNext},
    {&g_sync_item, LocalUiAction::BroadcastState},
    {&g_device_learn_item, LocalUiAction::GenericLearnNew},
    {&g_slot_next_item, LocalUiAction::SlotNext},
    {&g_slot_prev_item, LocalUiAction::SlotPrevious},
    {&g_slot_reload_item, LocalUiAction::ReloadSlot},
    {&g_slot_sync_item, LocalUiAction::BroadcastState},
    {&g_wifi_item, LocalUiAction::ResetWifi},
    {&g_mqtt_item, LocalUiAction::ResetMqtt},
    {&g_ha_item, LocalUiAction::BroadcastState},
    {&g_ble_item, LocalUiAction::ResetBle},
    {&g_provision_item, LocalUiAction::StartWifiProvisioning},
    {&g_turbo_item, LocalUiAction::TurboToggle},
    {&g_quiet_item, LocalUiAction::QuietToggle},
    {&g_econo_item, LocalUiAction::EconoToggle},
    {&g_light_item, LocalUiAction::LightToggle},
    {&g_filter_item, LocalUiAction::FilterToggle},
    {&g_clean_item, LocalUiAction::CleanToggle},
    {&g_beep_item, LocalUiAction::BeepToggle},
    {&g_ifeel_item, LocalUiAction::IFeelToggle},
};

bool is_back_item(const astra::Menu *item)
{
    return (item == &g_control_back_item) ||
           (item == &g_device_page_back_item) ||
           (item == &g_slot_back_item) ||
           (item == &g_slot_type_back_item) ||
           (item == &g_more_back_item);
}

void set_pending_action(LocalUiAction action, uint8_t value = 0U)
{
    if ((LocalUiAction::None != action) && (LocalUiAction::None == g_pending_event.action))
    {
        g_pending_event.action = action;
        g_pending_event.value = value;
    }
}

void set_title(astra::Menu &item, const char *format, ...)
{
    char text[64];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (item.title != text)
    {
        item.title.assign(text);
    }
}

const char *yes_no_cn(bool value)
{
    return value ? "已连" : "未连";
}

const char *on_off_cn(bool value)
{
    return value ? "开" : "关";
}

const char *ha_state_cn()
{
    if (!g_ha_status.enabled)
    {
        return "关闭";
    }
    if (!g_ha_status.mqtt_configured)
    {
        return "未配置";
    }
    if (g_ha_status.subscriptions_ready)
    {
        return "就绪";
    }
    if (g_ha_status.discovery_published)
    {
        return "已发现";
    }
    return "等待";
}

const char *mode_cn(const char *mode)
{
    if (0 == strcmp(mode, "cool"))
    {
        return "制冷";
    }
    if (0 == strcmp(mode, "heat"))
    {
        return "制热";
    }
    if (0 == strcmp(mode, "dry"))
    {
        return "除湿";
    }
    if (0 == strcmp(mode, "fan"))
    {
        return "送风";
    }
    if (0 == strcmp(mode, "auto"))
    {
        return "自动";
    }
    return "关";
}

const char *fan_cn(const char *fan)
{
    if (0 == strcmp(fan, "min"))
    {
        return "最小";
    }
    if (0 == strcmp(fan, "low"))
    {
        return "低";
    }
    if (0 == strcmp(fan, "medium"))
    {
        return "中";
    }
    if (0 == strcmp(fan, "high"))
    {
        return "高";
    }
    if (0 == strcmp(fan, "max"))
    {
        return "最大";
    }
    if (0 == strcmp(fan, "mediumHigh"))
    {
        return "中高";
    }
    return "自动";
}

const char *swing_cn(const char *swing)
{
    if (0 == strcmp(swing, "off"))
    {
        return "关";
    }
    return "开";
}

int rounded_temp(float value)
{
    return static_cast<int>(value + ((value >= 0.0f) ? 0.5f : -0.5f));
}

void set_toggle_title(astra::Menu &item, const char *name, bool enabled)
{
    set_title(item, "%s %s", name, enabled ? "关" : "开");
}

std::vector<unsigned char> make_icon_buffer()
{
    return std::vector<unsigned char>(static_cast<size_t>(kIconStride) * kIconHeight, 0U);
}

void icon_set(std::vector<unsigned char> &icon, int x, int y)
{
    if ((x < 0) || (x >= kIconWidth) || (y < 0) || (y >= kIconHeight))
    {
        return;
    }

    const size_t index = static_cast<size_t>(y) * kIconStride + static_cast<size_t>(x / 8);
    icon[index] = static_cast<unsigned char>(icon[index] | (1U << static_cast<unsigned int>(x % 8)));
}

void icon_hline(std::vector<unsigned char> &icon, int x, int y, int w)
{
    for (int i = 0; i < w; i++)
    {
        icon_set(icon, x + i, y);
    }
}

void icon_vline(std::vector<unsigned char> &icon, int x, int y, int h)
{
    for (int i = 0; i < h; i++)
    {
        icon_set(icon, x, y + i);
    }
}

void icon_rect(std::vector<unsigned char> &icon, int x, int y, int w, int h)
{
    icon_hline(icon, x, y, w);
    icon_hline(icon, x, y + h - 1, w);
    icon_vline(icon, x, y, h);
    icon_vline(icon, x + w - 1, y, h);
}

void icon_box(std::vector<unsigned char> &icon, int x, int y, int w, int h)
{
    for (int row = 0; row < h; row++)
    {
        icon_hline(icon, x, y + row, w);
    }
}

void icon_line(std::vector<unsigned char> &icon, int x0, int y0, int x1, int y1)
{
    const int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    const int sx = (x0 < x1) ? 1 : -1;
    const int dy = (y1 > y0) ? (y0 - y1) : (y1 - y0);
    const int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    while (true)
    {
        icon_set(icon, x0, y0);
        if ((x0 == x1) && (y0 == y1))
        {
            break;
        }
        const int e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

std::vector<unsigned char> make_aircon_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 3, 6, 24, 10);
    icon_hline(icon, 6, 12, 18);
    icon_box(icon, 22, 8, 2, 2);
    icon_line(icon, 8, 18, 4, 24);
    icon_line(icon, 15, 18, 15, 25);
    icon_line(icon, 22, 18, 26, 24);
    return icon;
}

std::vector<unsigned char> make_slots_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 5, 5, 9, 9);
    icon_rect(icon, 16, 5, 9, 9);
    icon_rect(icon, 5, 16, 9, 9);
    icon_rect(icon, 16, 16, 9, 9);
    icon_box(icon, 8, 8, 3, 3);
    return icon;
}

std::vector<unsigned char> make_device_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 3, 5, 24, 17);
    icon_hline(icon, 8, 25, 14);
    icon_line(icon, 11, 26, 19, 26);
    icon_line(icon, 15, 22, 15, 26);
    icon_box(icon, 22, 8, 2, 2);
    return icon;
}

std::vector<unsigned char> make_network_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 11, 19, 8, 5);
    icon_line(icon, 6, 16, 15, 8);
    icon_line(icon, 24, 16, 15, 8);
    icon_line(icon, 9, 19, 15, 14);
    icon_line(icon, 21, 19, 15, 14);
    icon_box(icon, 14, 4, 3, 3);
    return icon;
}

std::vector<unsigned char> make_more_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 4, 4, 22, 22);
    icon_box(icon, 8, 8, 4, 4);
    icon_box(icon, 18, 8, 4, 4);
    icon_box(icon, 8, 18, 4, 4);
    icon_box(icon, 18, 18, 4, 4);
    return icon;
}

void add_control_items()
{
    (void) g_control_page.addItem(&g_power_item);
    (void) g_control_page.addItem(&g_temp_up_item);
    (void) g_control_page.addItem(&g_temp_down_item);
    (void) g_control_page.addItem(&g_mode_item);
    (void) g_control_page.addItem(&g_fan_item);
    (void) g_control_page.addItem(&g_swing_v_item);
    (void) g_control_page.addItem(&g_swing_h_item);
    (void) g_control_page.addItem(&g_turbo_item);
    (void) g_control_page.addItem(&g_quiet_item);
    (void) g_control_page.addItem(&g_econo_item);
    (void) g_control_page.addItem(&g_light_item);
    (void) g_control_page.addItem(&g_sync_item);
    (void) g_control_page.addItem(&g_control_back_item);
}

void add_slot_items()
{
    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        set_title(g_slot_items[slot], "槽%u", static_cast<unsigned int>(slot + 1U));
        (void) g_slot_page.addItem(&g_slot_items[slot]);
    }
}

void add_slot_type_items()
{
    for (size_t i = 0U; i < (sizeof(g_slot_type_items) / sizeof(g_slot_type_items[0])); i++)
    {
        (void) g_slot_type_page.addItem(g_slot_type_items[i]);
    }
    (void) g_slot_type_page.addItem(&g_slot_type_back_item);
}

void add_device_items()
{
    g_device_page.childMenu.clear();
    (void) g_device_page.addItem(&g_device_type_item);
    (void) g_device_page.addItem(&g_device_name_item);
    (void) g_device_page.addItem(&g_device_learn_item);

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (g_generic_status.command_valid[i])
        {
            (void) g_device_page.addItem(g_device_command_items[i]);
        }
    }
    (void) g_device_page.addItem(&g_device_page_back_item);
}

void rebuild_device_items()
{
    astra::Menu *selected = NULL;
    if ((g_device_page.getItemNum() > 0U) &&
        (g_device_page.selectIndex < g_device_page.childMenu.size()))
    {
        selected = g_device_page.childMenu[g_device_page.selectIndex];
    }

    add_device_items();
    g_device_page.selectIndex = 0U;
    if (NULL != selected)
    {
        for (uint8_t i = 0U; i < g_device_page.getItemNum(); i++)
        {
            if (g_device_page.childMenu[i] == selected)
            {
                g_device_page.selectIndex = i;
                break;
            }
        }
    }

    if (g_current_page == &g_device_page)
    {
        g_device_page.childPosInit(g_camera.getPosition());
        g_selector.inject(&g_device_page);
        g_selector.setPosition();
    }
}

void add_network_items()
{
    (void) g_network_page.addItem(&g_wifi_item);
    (void) g_network_page.addItem(&g_mqtt_item);
    (void) g_network_page.addItem(&g_ha_item);
    (void) g_network_page.addItem(&g_ble_item);
    (void) g_network_page.addItem(&g_provision_item);
}

void add_more_items()
{
    (void) g_more_page.addItem(&g_filter_item);
    (void) g_more_page.addItem(&g_clean_item);
    (void) g_more_page.addItem(&g_beep_item);
    (void) g_more_page.addItem(&g_ifeel_item);
    (void) g_more_page.addItem(&g_more_back_item);
}

void build_pages()
{
    if (g_pages_built)
    {
        return;
    }

    astra::getUIConfig().mainFont = astra_ui_port_main_font();
    astra::getUIConfig().logoCopyRightFont = astra_ui_port_main_font();
    astra::getUIConfig().listAnimationSpeed = 96.0f;
    astra::getUIConfig().tileAnimationSpeed = 96.0f;
    astra::getUIConfig().selectorXAnimationSpeed = 92.0f;
    astra::getUIConfig().selectorYAnimationSpeed = 92.0f;
    astra::getUIConfig().selectorWidthAnimationSpeed = 92.0f;
    astra::getUIConfig().selectorHeightAnimationSpeed = 92.0f;
    astra::getUIConfig().cameraAnimationSpeed = 90.0f;

    g_control_page.pic = make_aircon_icon();
    g_device_page.pic = make_device_icon();
    g_slot_page.pic = make_slots_icon();
    g_network_page.pic = make_network_icon();
    g_more_page.pic = make_more_icon();

    add_control_items();
    add_device_items();
    add_slot_items();
    add_slot_type_items();
    add_network_items();
    add_more_items();

    (void) g_main_page.addItem(&g_control_page);
    (void) g_main_page.addItem(&g_device_page);
    (void) g_main_page.addItem(&g_slot_page);
    (void) g_main_page.addItem(&g_network_page);
    (void) g_main_page.addItem(&g_more_page);

    g_current_page = &g_main_page;
    g_main_page.childPosInit(g_camera.getPosition());
    g_selector.inject(&g_main_page);
    g_camera.init(g_main_page.getType());
    g_pages_built = true;
}

void update_dynamic_titles()
{
    if (g_air_status.valid)
    {
        set_title(g_control_page,
                  g_air_status.power ? "空调 %dC" : "空调 关闭",
                  rounded_temp(g_air_status.degrees));
        set_title(g_status_item,
                  "槽%d %s %dC %s",
                  static_cast<int>(g_active_slot + 1U),
                  on_off_cn(g_air_status.power),
                  rounded_temp(g_air_status.degrees),
                  mode_cn(g_air_status.mode));
    }
    else
    {
        set_title(g_control_page, "空调 未学");
        set_title(g_status_item, "槽%d 未学习", static_cast<int>(g_active_slot + 1U));
    }

    set_title(g_slot_page, "槽位");
    set_title(g_network_page, "状态");
    set_title(g_more_page, "更多");

    set_title(g_device_page,
               "%s %u/%u",
               g_generic_status.device_name[0] != '\0' ? g_generic_status.device_name : "设备",
               static_cast<unsigned int>(g_generic_status.learned_count),
               static_cast<unsigned int>(APP_GENERIC_IR_COMMAND_COUNT));
    set_title(g_device_type_item,
               "设备类型 %s",
               g_generic_status.type_label[0] != '\0' ? g_generic_status.type_label : "电视");
    set_title(g_device_name_item,
              "设备名称 %s",
              g_generic_status.device_name[0] != '\0' ? g_generic_status.device_name : "未命名");
    set_title(g_device_learn_item,
              g_generic_status.learning ? "新增按键 学习中" : "新增按键 %u/%u",
              static_cast<unsigned int>(g_generic_status.learned_count),
              static_cast<unsigned int>(APP_GENERIC_IR_COMMAND_COUNT));

    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (!g_generic_status.command_valid[i])
        {
            continue;
        }
        const GenericIrCommand command = static_cast<GenericIrCommand>(i);
        const char *state = "";
        if (g_generic_status.learning &&
            (0 == strcmp(g_generic_status.learning_key, GenericIrDeviceService::command_key(command))))
        {
            state = " 学习中";
        }
        const char *name = ('\0' != g_generic_status.command_names[i][0]) ?
                           g_generic_status.command_names[i] :
                           GenericIrDeviceService::command_label(command);
        set_title(*g_device_command_items[i], "%s%s", name, state);
    }

    set_title(g_power_item, "电源 %s", g_air_status.power ? "关" : "开");
    set_title(g_temp_up_item, "温度 +  当前%dC", rounded_temp(g_air_status.degrees));
    set_title(g_temp_down_item, "温度 -  当前%dC", rounded_temp(g_air_status.degrees));
    set_title(g_mode_item, "模式 %s", mode_cn(g_air_status.mode));
    set_title(g_fan_item, "风速 %s", fan_cn(g_air_status.fanspeed));
    set_title(g_swing_v_item, "上下摆风 %s", swing_cn(g_air_status.swingv));
    set_title(g_swing_h_item, "左右摆风 %s", swing_cn(g_air_status.swingh));
    set_title(g_sync_item, "同步状态");

    set_title(g_slot_status_item,
              "当前槽位 %d/%d",
              static_cast<int>(g_active_slot + 1U),
              static_cast<int>(g_slot_count));
    set_title(g_slot_next_item, "下个槽位");
    set_title(g_slot_prev_item, "上个槽位");
    set_title(g_slot_reload_item, "加载槽位");
    set_title(g_slot_sync_item, "同步状态");
    for (uint8_t slot = 0U; slot < APP_PROFILE_SLOT_COUNT; slot++)
    {
        set_title(g_slot_items[slot], "槽%u", static_cast<unsigned int>(slot + 1U));
    }

    static const char *const type_titles[] = {"空调", "电视", "机顶盒", "音响", "风扇", "其他"};
    for (uint8_t i = 0U; i < (sizeof(g_slot_type_items) / sizeof(g_slot_type_items[0])); i++)
    {
        if (g_type_confirm_ready && (g_type_confirm_index == i))
        {
            set_title(*g_slot_type_items[i], "%s 再按确认", type_titles[i]);
        }
        else
        {
            set_title(*g_slot_type_items[i], "%s", type_titles[i]);
        }
    }

    set_title(g_wifi_item, "WiFi %s", yes_no_cn(g_transport_status.station_ip[0] != '\0'));
    set_title(g_mqtt_item, "MQTT %s", yes_no_cn(g_transport_status.mqtt_connected));
    set_title(g_ha_item, "HA %s", ha_state_cn());
    set_title(g_ble_item, "BLE %s", yes_no_cn(g_transport_status.ble_connected));
    set_title(g_provision_item, "启动配网");

    set_toggle_title(g_turbo_item, "强劲", g_air_status.turbo);
    set_toggle_title(g_quiet_item, "静音", g_air_status.quiet);
    set_toggle_title(g_econo_item, "节能", g_air_status.econo);
    set_toggle_title(g_light_item, "灯光", g_air_status.light);
    set_toggle_title(g_filter_item, "滤网", g_air_status.filter);
    set_toggle_title(g_clean_item, "清洁", g_air_status.clean);
    set_toggle_title(g_beep_item, "蜂鸣", g_air_status.beep);
    set_toggle_title(g_ifeel_item, "体感", g_air_status.ifeel);
}

LocalUiAction action_for_item(const astra::Menu *item)
{
    for (size_t i = 0U; i < (sizeof(g_actions) / sizeof(g_actions[0])); i++)
    {
        if (g_actions[i].item == item)
        {
            return g_actions[i].action;
        }
    }
    return LocalUiAction::None;
}

int command_index_for_item(const astra::Menu *item)
{
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        if (item == g_device_command_items[i])
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void reset_slot_confirm()
{
    g_slot_confirm_ready = false;
    g_slot_confirm_index = 0U;
}

void reset_type_confirm()
{
    g_type_confirm_ready = false;
    g_type_confirm_index = 0U;
}

void open_page(astra::Menu *page, astra::Menu *parent)
{
    if ((NULL == page) || (NULL == parent))
    {
        return;
    }
    g_current_page->rememberCameraPos(g_camera.getPositionTrg());
    page->parent = parent;
    g_current_page = page;
    g_current_page->selectIndex = 0U;
    g_current_page->forePosInit();
    g_current_page->childPosInit(g_camera.getPosition());
    if (g_current_page->getType() == "List")
    {
        astra::List *const list = static_cast<astra::List *>(g_current_page);
        const float line_height = astra::getUIConfig().listLineHeight;
        uint8_t visible_items = (line_height > 0.0f) ?
                                static_cast<uint8_t>(static_cast<float>(APP_OLED_HEIGHT) / line_height) : 1U;
        visible_items = (0U == visible_items) ? 1U : visible_items;
        list->refreshBoundary(0U, static_cast<uint8_t>(visible_items - 1U));
        list->initFlag = false;
    }
    g_selector.inject(g_current_page);
    g_camera.goDirect(0.0f, 0.0f);
    reset_type_confirm();
}

void open_selected()
{
    if ((NULL == g_current_page) || (0U == g_current_page->getItemNum()))
    {
        return;
    }

    astra::Menu *next = g_current_page->getNextMenu();
    if ((NULL == next) || (0U == next->getItemNum()))
    {
        return;
    }

    g_current_page->rememberCameraPos(g_camera.getPositionTrg());
    g_current_page = next;
    g_current_page->forePosInit();
    g_current_page->childPosInit(g_camera.getPosition());
    g_current_page->selectIndex = ((g_current_page == &g_slot_page) && (g_active_slot < kDefaultSlotCount)) ?
                                   g_active_slot :
                                   0U;
    if (g_current_page->getType() == "List")
    {
        astra::List *const list = static_cast<astra::List *>(g_current_page);
        const float line_height = astra::getUIConfig().listLineHeight;
        uint8_t visible_items = (line_height > 0.0f) ?
                                static_cast<uint8_t>(static_cast<float>(APP_OLED_HEIGHT) / line_height) : 1U;
        if (0U == visible_items)
        {
            visible_items = 1U;
        }
        list->refreshBoundary(0U, static_cast<uint8_t>(visible_items - 1U));
        list->initFlag = false;
    }
    g_selector.inject(g_current_page);
    g_camera.goDirect(0.0f, 0.0f);
    if (g_current_page == &g_slot_page)
    {
        reset_slot_confirm();
        g_slot_scroll_y = -64.0f * static_cast<float>(g_current_page->selectIndex / 2U);
    }
}

void close_current()
{
    if ((NULL == g_current_page) || (NULL == g_current_page->getPreview()))
    {
        return;
    }

    g_current_page->rememberCameraPos(g_camera.getPositionTrg());
    g_current_page = g_current_page->getPreview();
    g_current_page->forePosInit();
    g_current_page->childPosInit(g_camera.getPosition());
    g_selector.inject(g_current_page);
    g_camera.goDirect(0.0f, 0.0f);
    reset_slot_confirm();
    reset_type_confirm();
}

void confirm_slot_page()
{
    if (0U == g_slot_page.getItemNum())
    {
        return;
    }

    uint8_t selected_slot = g_slot_page.selectIndex;
    if (selected_slot >= kDefaultSlotCount)
    {
        selected_slot = static_cast<uint8_t>(kDefaultSlotCount - 1U);
    }

    if (selected_slot >= g_slot_count)
    {
        return;
    }

    if ((selected_slot == g_active_slot) && g_air_status.learning)
    {
        reset_slot_confirm();
        set_pending_action(LocalUiAction::StopLearning);
        return;
    }

    if (g_slot_confirm_ready &&
        (g_slot_confirm_index == selected_slot) &&
        (selected_slot == g_active_slot))
    {
        reset_slot_confirm();
        open_page(&g_slot_type_page, &g_slot_page);
        return;
    }

    g_slot_confirm_ready = true;
    g_slot_confirm_index = selected_slot;
    set_pending_action(LocalUiAction::SelectSlot, selected_slot);
}

void confirm_slot_type_page()
{
    const uint8_t selected_type = g_slot_type_page.selectIndex;
    if (selected_type >= (sizeof(g_slot_type_items) / sizeof(g_slot_type_items[0])))
    {
        return;
    }

    if (g_type_confirm_ready && (g_type_confirm_index == selected_type))
    {
        set_pending_action(LocalUiAction::ConfigureSlotType, selected_type);
        reset_type_confirm();
        close_current();
        return;
    }

    g_type_confirm_ready = true;
    g_type_confirm_index = selected_type;
}

void confirm_selected()
{
    if ((NULL == g_current_page) || (0U == g_current_page->getItemNum()))
    {
        return;
    }

    if (g_current_page == &g_slot_page)
    {
        confirm_slot_page();
        return;
    }
    if (g_current_page == &g_slot_type_page)
    {
        astra::Menu *selected = g_current_page->getNextMenu();
        if (is_back_item(selected))
        {
            close_current();
        }
        else
        {
            confirm_slot_type_page();
        }
        return;
    }

    astra::Menu *selected = g_current_page->getNextMenu();
    if (NULL == selected)
    {
        return;
    }

    if (is_back_item(selected))
    {
        close_current();
        return;
    }

    if (selected == &g_device_type_item)
    {
        return;
    }

    const int command_index = command_index_for_item(selected);
    if (command_index >= 0)
    {
        set_pending_action(LocalUiAction::GenericSend, static_cast<uint8_t>(command_index));
        return;
    }

    if (selected->getItemNum() > 0U)
    {
        open_selected();
        return;
    }

    set_pending_action(action_for_item(selected));
}

void process_buttons()
{
    if (astra_ui_port_take_event(AstraUiButtonEvent::Next))
    {
        g_render_requested = true;
        g_selector.goNext();
        if (g_current_page == &g_slot_page)
        {
            reset_slot_confirm();
        }
        if (g_current_page == &g_slot_type_page)
        {
            reset_type_confirm();
        }
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Previous))
    {
        g_render_requested = true;
        g_selector.goPreview();
        if (g_current_page == &g_slot_page)
        {
            reset_slot_confirm();
        }
        if (g_current_page == &g_slot_type_page)
        {
            reset_type_confirm();
        }
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Confirm))
    {
        g_render_requested = true;
        confirm_selected();
        return;
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Back))
    {
        g_render_requested = true;
        astra::Menu *selected = ((NULL != g_current_page) && (g_current_page->getItemNum() > 0U)) ?
                                g_current_page->getNextMenu() : NULL;
        const int command_index = (g_current_page == &g_device_page) ?
                                  command_index_for_item(selected) : -1;
        if (command_index >= 0)
        {
            set_pending_action(LocalUiAction::GenericLearn, static_cast<uint8_t>(command_index));
        }
        else
        {
            close_current();
        }
    }
}

float font_width(const char *text)
{
    return static_cast<float>(astra_ui_port_text_width(text));
}

void draw_text(float x, float y, const char *text)
{
    astra_ui_port_draw_text(x, y, text);
}

void draw_centered_text(float x, float y, float width, const char *text)
{
    const float text_width = font_width(text);
    float text_x = x + ((width - text_width) / 2.0f);
    if (text_x < x)
    {
        text_x = x;
    }
    draw_text(text_x, y, text);
}

void draw_pill(float x, float y, float width, const char *text, bool filled)
{
    const float height = 11.0f;
    const float baseline = y + 9.0f;

    if (filled)
    {
        HAL::setDrawType(1U);
        HAL::drawRBox(x, y, width, height, 2.0f);
        HAL::setDrawType(0U);
        draw_centered_text(x, baseline, width, text);
        HAL::setDrawType(1U);
    }
    else
    {
        HAL::setDrawType(1U);
        HAL::drawRFrame(x, y, width, height, 2.0f);
        draw_centered_text(x, baseline, width, text);
    }
}

const char *control_option_title(const astra::Menu *item)
{
    if (item == &g_temp_up_item)
    {
        return "温度 +";
    }
    if (item == &g_temp_down_item)
    {
        return "温度 -";
    }
    if (item == &g_sync_item)
    {
        return "同步";
    }
    if (item == &g_control_back_item)
    {
        return "返回";
    }
    if (NULL == item)
    {
        return "";
    }
    return item->title.c_str();
}

void draw_control_status()
{
    if (!g_air_status.valid)
    {
        draw_centered_text(0.0f,
                           22.0f,
                           128.0f,
                           g_air_status.learning ? "正在学习" : "未学习");
        draw_centered_text(0.0f, 38.0f, 128.0f, "请先学习遥控器");
        return;
    }

    char temp_text[16];
    snprintf(temp_text, sizeof(temp_text), "%dC", rounded_temp(g_air_status.degrees));

    char fan_text[16];
    snprintf(fan_text, sizeof(fan_text), "风%s", fan_cn(g_air_status.fanspeed));

    char swing_v_text[16];
    snprintf(swing_v_text, sizeof(swing_v_text), "上下%s", swing_cn(g_air_status.swingv));

    char swing_h_text[16];
    snprintf(swing_h_text, sizeof(swing_h_text), "左右%s", swing_cn(g_air_status.swingh));

    draw_pill(2.0f, 3.0f, 25.0f, on_off_cn(g_air_status.power), g_air_status.power);
    HAL::drawRFrame(34.0f, 1.0f, 60.0f, 15.0f, 3.0f);
    draw_centered_text(34.0f, 12.0f, 60.0f, temp_text);
    draw_pill(99.0f, 3.0f, 27.0f, mode_cn(g_air_status.mode), true);

    draw_pill(2.0f, 19.0f, 40.0f, fan_text, false);
    draw_pill(44.0f, 19.0f, 40.0f, swing_v_text, false);
    draw_pill(86.0f, 19.0f, 40.0f, swing_h_text, false);

    draw_pill(2.0f, 35.0f, 29.0f, "强劲", g_air_status.turbo);
    draw_pill(34.0f, 35.0f, 29.0f, "静音", g_air_status.quiet);
    draw_pill(66.0f, 35.0f, 29.0f, "节能", g_air_status.econo);
    draw_pill(98.0f, 35.0f, 28.0f, "灯光", g_air_status.light);
}

void draw_control_option_row()
{
    HAL::setDrawType(1U);
    HAL::drawHLine(0.0f, 51.0f, 128.0f);

    const astra::Menu *selected = NULL;
    if ((g_control_page.getItemNum() > 0U) && (g_control_page.selectIndex < g_control_page.childMenu.size()))
    {
        selected = g_control_page.childMenu[g_control_page.selectIndex];
    }

    const char *title = control_option_title(selected);
    float target_width = font_width(title) + 18.0f;
    if (target_width < 46.0f)
    {
        target_width = 46.0f;
    }
    if (target_width > 112.0f)
    {
        target_width = 112.0f;
    }
    const float target_x = (128.0f - target_width) / 2.0f;

    if (!g_control_option_animation_ready)
    {
        g_control_option_box_x = target_x;
        g_control_option_box_width = target_width;
        g_control_option_animation_ready = true;
    }
    astra::Animation::move(&g_control_option_box_x, target_x, kControlOptionAnimationSpeed);
    astra::Animation::move(&g_control_option_box_width, target_width, kControlOptionAnimationSpeed);

    HAL::drawRBox(g_control_option_box_x, 53.0f, g_control_option_box_width, 10.0f, 2.0f);
    HAL::setDrawType(0U);
    draw_centered_text(g_control_option_box_x, 62.0f, g_control_option_box_width, title);
    HAL::setDrawType(1U);
    draw_text(3.0f, 62.0f, "<");
    draw_text(119.0f, 62.0f, ">");
}

void render_control_page()
{
    draw_control_status();
    draw_control_option_row();
}

void fit_text(const char *text, float max_width, char *out, size_t out_size)
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }
    snprintf(out, out_size, "%s", (NULL == text) ? "" : text);
    while ((out[0] != '\0') && (font_width(out) > max_width))
    {
        size_t length = strlen(out);
        if (0U == length)
        {
            break;
        }
        length--;
        while ((length > 0U) && ((static_cast<uint8_t>(out[length]) & 0xC0U) == 0x80U))
        {
            length--;
        }
        out[length] = '\0';
    }
}

void slot_protocol_text(uint8_t slot, char *out, size_t out_size)
{
    const char *text = "未学习";
    if (slot == g_active_slot)
    {
        if (g_air_status.learning)
        {
            text = "等待红外";
        }
        else if (g_air_status.valid)
        {
            text = g_air_status.protocol;
        }
        else if ((slot < kDefaultSlotCount) && g_slot_summaries[slot].valid)
        {
            text = g_slot_summaries[slot].protocol;
        }
    }
    else if ((slot < kDefaultSlotCount) && g_slot_summaries[slot].valid)
    {
        text = g_slot_summaries[slot].protocol;
    }
    fit_text(text, 82.0f, out, out_size);
}

const char *slot_badge_text(uint8_t slot, bool selected)
{
    if ((slot == g_active_slot) && g_air_status.learning)
    {
        return "学习中";
    }
    if (selected && g_slot_confirm_ready && (g_slot_confirm_index == slot))
    {
        return "再按设置";
    }
    if (slot == g_active_slot)
    {
        return "当前";
    }
    return "";
}

void draw_slot_card(uint8_t slot, float y)
{
    const bool selected = (g_slot_page.selectIndex == slot);
    char protocol[24];
    slot_protocol_text(slot, protocol, sizeof(protocol));
    const char *badge = slot_badge_text(slot, selected);

    char slot_title[12];
    snprintf(slot_title, sizeof(slot_title), "槽%d", static_cast<int>(slot + 1U));

    HAL::setDrawType(1U);
    if (selected)
    {
        HAL::drawRBox(2.0f, y, 124.0f, 29.0f, 3.0f);
        HAL::setDrawType(0U);
    }
    else
    {
        HAL::drawRFrame(2.0f, y, 124.0f, 29.0f, 3.0f);
        HAL::setDrawType(1U);
    }

    draw_text(9.0f, y + 12.0f, slot_title);
    if ('\0' != badge[0])
    {
        draw_centered_text(70.0f, y + 12.0f, 50.0f, badge);
    }
    draw_text(9.0f, y + 25.0f, "设备");
    draw_centered_text(45.0f, y + 25.0f, 76.0f, protocol);
    HAL::setDrawType(1U);
}

void render_slot_page()
{
    uint8_t selected_slot = g_slot_page.selectIndex;
    if (selected_slot >= kDefaultSlotCount)
    {
        selected_slot = static_cast<uint8_t>(kDefaultSlotCount - 1U);
    }
    const float target_y = -64.0f * static_cast<float>(selected_slot / 2U);
    astra::Animation::move(&g_slot_scroll_y, target_y, kSlotPageAnimationSpeed);

    for (uint8_t slot = 0U; (slot < kDefaultSlotCount) && (slot < g_slot_count); slot++)
    {
        const float y = 2.0f + (static_cast<float>(slot) * 32.0f) + g_slot_scroll_y;
        if ((y > -30.0f) && (y < 64.0f))
        {
            draw_slot_card(slot, y);
        }
    }
}

void draw_network_item(uint8_t index, const char *title)
{
    const float y = 2.0f + (static_cast<float>(index) * 12.0f);
    const bool selected = (g_network_page.selectIndex == index);

    HAL::setDrawType(1U);
    if (selected)
    {
        HAL::drawRBox(2.0f, y, 40.0f, 11.0f, 2.0f);
        HAL::setDrawType(0U);
    }
    else
    {
        HAL::drawRFrame(2.0f, y, 40.0f, 11.0f, 2.0f);
        HAL::setDrawType(1U);
    }
    draw_centered_text(2.0f, y + 9.0f, 40.0f, title);
    HAL::setDrawType(1U);
}

void draw_network_detail_line(float y, const char *text)
{
    char fitted[96];
    fit_text(text, 73.0f, fitted, sizeof(fitted));
    draw_centered_text(49.0f, y, 73.0f, fitted);
}

void draw_wifi_detail()
{
    const bool connected = (g_transport_status.station_ip[0] != '\0');
    const bool configured = (g_transport_status.station_ssid[0] != '\0') || (APP_WIFI_STA_SSID[0] != '\0');
    const char *ssid = (g_transport_status.station_ssid[0] != '\0') ?
                       g_transport_status.station_ssid :
                       APP_WIFI_STA_SSID;
    const char *ip = connected ? g_transport_status.station_ip : "--";

    draw_network_detail_line(13.0f,
                             g_transport_status.wifi_provisioning ?
                             "WiFi 配网" :
                             (connected ? "WiFi 已连" : "WiFi 未连"));
    draw_network_detail_line(27.0f, "SSID");
    draw_network_detail_line(40.0f, configured ? ssid : "未配置");
    draw_network_detail_line(54.0f, ip);
}

void draw_mqtt_detail()
{
    char host[96];
    char port[24];
    snprintf(host, sizeof(host), "%s", APP_MQTT_HOST[0] ? APP_MQTT_HOST : "--");
    snprintf(port, sizeof(port), "端口 %u", static_cast<unsigned int>(APP_MQTT_PORT));

    draw_network_detail_line(13.0f, g_transport_status.mqtt_connected ? "MQTT 已连" : "MQTT 未连");
    draw_network_detail_line(29.0f, host);
    draw_network_detail_line(45.0f, port);
}

void draw_ha_detail()
{
    char state[24];
    char flags[48];
    snprintf(state, sizeof(state), "HA %s", ha_state_cn());
    snprintf(flags,
             sizeof(flags),
             "发现%s 订阅%s",
             g_ha_status.discovery_published ? "开" : "关",
             g_ha_status.subscriptions_ready ? "开" : "关");

    draw_network_detail_line(13.0f, state);
    draw_network_detail_line(29.0f, g_ha_status.base_topic[0] ? g_ha_status.base_topic : "--");
    draw_network_detail_line(45.0f, flags);
}

void draw_ble_detail()
{
    char service[32];
    char chars[40];
    snprintf(service, sizeof(service), "服务 %u", static_cast<unsigned int>(APP_BLE_GATT_SERVICE_INDEX));
    snprintf(chars,
             sizeof(chars),
             "写%u 通%u",
             static_cast<unsigned int>(APP_BLE_GATT_WRITE_CHAR_INDEX),
             static_cast<unsigned int>(APP_BLE_GATT_NOTIFY_CHAR_INDEX));

    draw_network_detail_line(13.0f, g_transport_status.ble_connected ? "BLE 已连" : "BLE 未连");
    draw_network_detail_line(29.0f, service);
    draw_network_detail_line(45.0f, chars);
}

void draw_provision_detail()
{
    draw_network_detail_line(13.0f, "蓝牙配网");
    draw_network_detail_line(29.0f, g_transport_status.wifi_provisioning ? "已启动" : "未启动");
    draw_network_detail_line(45.0f, "BLUFI_RA4M2_IR");
}

void render_network_page()
{
    draw_network_item(0U, "WiFi");
    draw_network_item(1U, "MQTT");
    draw_network_item(2U, "HA");
    draw_network_item(3U, "BLE");
    draw_network_item(4U, "配网");

    HAL::setDrawType(1U);
    HAL::drawRFrame(45.0f, 2.0f, 81.0f, 60.0f, 3.0f);

    switch (g_network_page.selectIndex)
    {
        case 0U:
            draw_wifi_detail();
            break;
        case 1U:
            draw_mqtt_detail();
            break;
        case 2U:
            draw_ha_detail();
            break;
        case 3U:
            draw_ble_detail();
            break;
        case 4U:
        default:
            draw_provision_detail();
            break;
    }
}

void draw_notice()
{
    if (g_notice_text[0] == '\0')
    {
        return;
    }
    if (static_cast<int32_t>(millis() - g_notice_until_ms) >= 0)
    {
        g_notice_text[0] = '\0';
        g_notice_until_ms = 0U;
        return;
    }

    const float text_width = font_width(g_notice_text);
    const float text_height = HAL::getFontHeight();
    const float box_width = (text_width > 114.0f) ? 124.0f : (text_width + 10.0f);
    const float box_height = text_height + 5.0f;
    const float x = (128.0f - box_width) / 2.0f;
    const float y = 20.0f;

    HAL::setDrawType(1U);
    HAL::drawRBox(x, y, box_width, box_height, 2.0f);
    HAL::setDrawType(0U);
    draw_text(x + 5.0f, y + text_height, g_notice_text);
    HAL::setDrawType(1U);
}

void render_ui()
{
    HAL::setFont(astra_ui_port_main_font());
    HAL::canvasClear();
    if (g_current_page == &g_control_page)
    {
        render_control_page();
        draw_notice();
        HAL::canvasUpdate();
        return;
    }
    if (g_current_page == &g_slot_page)
    {
        render_slot_page();
        draw_notice();
        HAL::canvasUpdate();
        return;
    }
    if (g_current_page == &g_network_page)
    {
        render_network_page();
        draw_notice();
        HAL::canvasUpdate();
        return;
    }

    g_camera.update(g_current_page, &g_selector);
    g_camera_position[0] = g_camera.x;
    g_camera_position[1] = g_camera.y;
    g_current_page->render(g_camera_position);
    g_selector.render(g_camera_position);
    draw_notice();
    HAL::canvasUpdate();
}

const char *translate_notice(const char *message)
{
    if (NULL == message)
    {
        return "";
    }
    if (0 == strcmp(message, "LEARN FIRST"))
    {
        return "请先学习";
    }
    if (0 == strcmp(message, "LEARN START"))
    {
        return "开始学习";
    }
    if (0 == strcmp(message, "LEARN STOP"))
    {
        return "停止学习";
    }
    if (0 == strcmp(message, "SYNCED"))
    {
        return "同步成功";
    }
    if (0 == strcmp(message, "RESET WIFI"))
    {
        return "重试网络";
    }
    if (0 == strcmp(message, "RESET BLE"))
    {
        return "重启配网";
    }
    if (0 == strcmp(message, "RESET MQTT"))
    {
        return "重试MQTT";
    }
    if (0 == strcmp(message, "IR ERROR"))
    {
        return "发射失败";
    }
    if (0 == strcmp(message, "SLOT EMPTY"))
    {
        return "空槽位";
    }
    if (0 == strcmp(message, "SLOT LOADED"))
    {
        return "槽位已加载";
    }
    if (0 == strcmp(message, "PROFILE BAD"))
    {
        return "加载失败";
    }
    return message;
}
}

LocalUi::LocalUi() :
    last_button_poll_ms_(0U),
    last_frame_ms_(0U),
    started_(false)
{
}

void LocalUi::begin()
{
    if (started_)
    {
        return;
    }

    if (!astra_ui_port_begin())
    {
        return;
    }

    build_pages();
    started_ = true;
    last_button_poll_ms_ = millis();
    last_frame_ms_ = last_button_poll_ms_;
    g_render_requested = true;
}

void LocalUi::set_profile_slot(uint8_t active_slot, uint8_t slot_count)
{
    g_active_slot = active_slot;
    g_slot_count = (slot_count == 0U) ? kDefaultSlotCount : slot_count;
    if (g_slot_count > kDefaultSlotCount)
    {
        g_slot_count = kDefaultSlotCount;
    }
}

void LocalUi::set_profile_slot_summary(uint8_t slot, bool valid, const char *summary, bool generic)
{
    if (slot >= kDefaultSlotCount)
    {
        return;
    }

    g_slot_summaries[slot].valid = valid;
    g_slot_summaries[slot].generic = generic;
    snprintf(g_slot_summaries[slot].protocol,
             sizeof(g_slot_summaries[slot].protocol),
             "%s",
             (NULL == summary) ? "" : summary);
}

void LocalUi::set_home_assistant_status(const HomeAssistantStatus &status)
{
    g_ha_status = status;
}

void LocalUi::set_generic_device_status(const GenericIrDeviceStatus &status)
{
    bool structure_changed = (0 != strcmp(g_generic_status.type, status.type));
    for (uint8_t i = 0U; i < APP_GENERIC_IR_COMMAND_COUNT; i++)
    {
        structure_changed = structure_changed ||
                            (g_generic_status.command_valid[i] != status.command_valid[i]);
    }
    g_generic_status = status;
    if (g_pages_built && structure_changed)
    {
        rebuild_device_items();
    }
}

void LocalUi::poll(const AirconIrService &ir,
                   const EspAtTransport &transport,
                   LocalUiEvent *event)
{
    if (!started_)
    {
        begin();
    }

    ir.status(&g_air_status);
    transport.status(&g_transport_status);

    const uint32_t now = millis();
    if (started_ && ((now - last_button_poll_ms_) >= kButtonPollMs))
    {
        astra_ui_port_poll_buttons();
        process_buttons();
        last_button_poll_ms_ = now;
    }

    const bool should_render = g_render_requested ||
                               (!ir.is_learning() && ((now - last_frame_ms_) >= kUiFrameMs));
    if (started_ && should_render)
    {
        update_dynamic_titles();
        if (g_current_page->getType() == "List")
        {
            g_selector.setPosition();
        }
        render_ui();
        last_frame_ms_ = now;
        g_render_requested = false;
    }

    if (NULL != event)
    {
        *event = g_pending_event;
    }
    g_pending_event = {LocalUiAction::None, 0U};
}

void LocalUi::notify(const char *message)
{
    snprintf(g_notice_text, sizeof(g_notice_text), "%s", translate_notice(message));
    g_notice_until_ms = millis() + kNoticeMs;
    g_render_requested = true;
}

void LocalUi::diagnostics_json(char *out, size_t out_size) const
{
    if ((NULL == out) || (0U == out_size))
    {
        return;
    }

    AstraUiPortStatus status = {};
    astra_ui_port_status(&status);
    snprintf(out,
             out_size,
             "{\"started\":%s,\"oled_ready\":%s,\"spi_open\":%s,"
             "\"init_count\":%lu,\"spi_write_count\":%lu,"
             "\"spi_error_count\":%lu,\"spi_timeout_count\":%lu,"
             "\"last_spi_error\":\"0x%08lx\","
             "\"keys\":{\"next\":%lu,\"previous\":%lu,\"confirm\":%lu,\"back\":%lu}}",
             started_ ? "true" : "false",
             status.ready ? "true" : "false",
             status.spi_open ? "true" : "false",
             static_cast<unsigned long>(status.init_count),
             static_cast<unsigned long>(status.spi_write_count),
             static_cast<unsigned long>(status.spi_error_count),
             static_cast<unsigned long>(status.spi_timeout_count),
             static_cast<unsigned long>(status.last_spi_error),
             static_cast<unsigned long>(status.next_event_count),
             static_cast<unsigned long>(status.previous_event_count),
             static_cast<unsigned long>(status.confirm_event_count),
             static_cast<unsigned long>(status.back_event_count));
}
