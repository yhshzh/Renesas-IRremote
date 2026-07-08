#include "app/local_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "Arduino.h"
#include "app/astra_ui_port.h"
#include "astra/config/config.h"
#include "astra/ui/item/camera/camera.h"
#include "astra/ui/item/menu/menu.h"
#include "astra/ui/item/selector/selector.h"
#include "hal/hal.h"

namespace
{
constexpr uint32_t kUiFrameMs = 8U;
constexpr uint32_t kNoticeMs = 1400U;
constexpr uint8_t kDefaultSlotCount = 4U;
constexpr uint8_t kIconWidth = 30U;
constexpr uint8_t kIconHeight = 30U;
constexpr uint8_t kIconStride = (kIconWidth + 7U) / 8U;

AirconStatus g_air_status;
TransportStatus g_transport_status;
HomeAssistantStatus g_ha_status;
LocalUiAction g_pending_action = LocalUiAction::None;
uint8_t g_active_slot = 0U;
uint8_t g_slot_count = kDefaultSlotCount;
uint32_t g_notice_until_ms = 0U;
char g_notice_text[48] = {};
bool g_pages_built = false;

astra::Tile g_main_page("主菜单");
astra::List g_control_page("空调");
astra::List g_learn_page("学习");
astra::List g_slot_page("槽位");
astra::List g_network_page("联网");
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

astra::List g_learn_toggle_item("开始学习");
astra::List g_learn_slot_item("当前槽位");
astra::List g_learn_slot_next_item("下个槽位");
astra::List g_learn_slot_prev_item("上个槽位");
astra::List g_learn_reload_item("加载槽位");
astra::List g_learn_back_item("返回");

astra::List g_slot_status_item("当前槽位");
astra::List g_slot_next_item("下个槽位");
astra::List g_slot_prev_item("上个槽位");
astra::List g_slot_reload_item("加载槽位");
astra::List g_slot_sync_item("同步状态");
astra::List g_slot_back_item("返回");

astra::List g_wifi_item("WiFi");
astra::List g_mqtt_item("MQTT");
astra::List g_ha_item("Home Assistant");
astra::List g_ble_item("BLE");
astra::List g_network_sync_item("同步状态");
astra::List g_reset_wifi_item("重置网络");
astra::List g_reset_ble_item("重置蓝牙");
astra::List g_network_back_item("返回");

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
    {&g_learn_toggle_item, LocalUiAction::StartLearning},
    {&g_learn_slot_next_item, LocalUiAction::SlotNext},
    {&g_learn_slot_prev_item, LocalUiAction::SlotPrevious},
    {&g_learn_reload_item, LocalUiAction::ReloadSlot},
    {&g_slot_next_item, LocalUiAction::SlotNext},
    {&g_slot_prev_item, LocalUiAction::SlotPrevious},
    {&g_slot_reload_item, LocalUiAction::ReloadSlot},
    {&g_slot_sync_item, LocalUiAction::BroadcastState},
    {&g_network_sync_item, LocalUiAction::BroadcastState},
    {&g_reset_wifi_item, LocalUiAction::ResetWifi},
    {&g_reset_ble_item, LocalUiAction::ResetBle},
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
           (item == &g_learn_back_item) ||
           (item == &g_slot_back_item) ||
           (item == &g_network_back_item) ||
           (item == &g_more_back_item);
}

void set_pending_action(LocalUiAction action)
{
    g_pending_action = action;
}

void set_title(astra::Menu &item, const char *format, ...)
{
    char text[64];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    item.title = text;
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

std::vector<unsigned char> make_learn_icon()
{
    std::vector<unsigned char> icon = make_icon_buffer();
    icon_rect(icon, 6, 4, 18, 22);
    icon_rect(icon, 9, 7, 12, 8);
    icon_box(icon, 11, 18, 8, 2);
    icon_line(icon, 21, 8, 27, 4);
    icon_line(icon, 21, 12, 28, 12);
    icon_line(icon, 21, 16, 27, 20);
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
    (void) g_control_page.addItem(&g_status_item);
    (void) g_control_page.addItem(&g_power_item);
    (void) g_control_page.addItem(&g_temp_up_item);
    (void) g_control_page.addItem(&g_temp_down_item);
    (void) g_control_page.addItem(&g_mode_item);
    (void) g_control_page.addItem(&g_fan_item);
    (void) g_control_page.addItem(&g_swing_v_item);
    (void) g_control_page.addItem(&g_swing_h_item);
    (void) g_control_page.addItem(&g_sync_item);
    (void) g_control_page.addItem(&g_control_back_item);
}

void add_learn_items()
{
    (void) g_learn_page.addItem(&g_learn_toggle_item);
    (void) g_learn_page.addItem(&g_learn_slot_item);
    (void) g_learn_page.addItem(&g_learn_slot_next_item);
    (void) g_learn_page.addItem(&g_learn_slot_prev_item);
    (void) g_learn_page.addItem(&g_learn_reload_item);
    (void) g_learn_page.addItem(&g_learn_back_item);
}

void add_slot_items()
{
    (void) g_slot_page.addItem(&g_slot_status_item);
    (void) g_slot_page.addItem(&g_slot_next_item);
    (void) g_slot_page.addItem(&g_slot_prev_item);
    (void) g_slot_page.addItem(&g_slot_reload_item);
    (void) g_slot_page.addItem(&g_slot_sync_item);
    (void) g_slot_page.addItem(&g_slot_back_item);
}

void add_network_items()
{
    (void) g_network_page.addItem(&g_wifi_item);
    (void) g_network_page.addItem(&g_mqtt_item);
    (void) g_network_page.addItem(&g_ha_item);
    (void) g_network_page.addItem(&g_ble_item);
    (void) g_network_page.addItem(&g_network_sync_item);
    (void) g_network_page.addItem(&g_reset_wifi_item);
    (void) g_network_page.addItem(&g_reset_ble_item);
    (void) g_network_page.addItem(&g_network_back_item);
}

void add_more_items()
{
    (void) g_more_page.addItem(&g_turbo_item);
    (void) g_more_page.addItem(&g_quiet_item);
    (void) g_more_page.addItem(&g_econo_item);
    (void) g_more_page.addItem(&g_light_item);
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
    astra::getUIConfig().listAnimationSpeed = 99.0f;
    astra::getUIConfig().tileAnimationSpeed = 99.0f;
    astra::getUIConfig().selectorXAnimationSpeed = 99.0f;
    astra::getUIConfig().selectorYAnimationSpeed = 99.0f;
    astra::getUIConfig().selectorWidthAnimationSpeed = 99.0f;
    astra::getUIConfig().selectorHeightAnimationSpeed = 99.0f;
    astra::getUIConfig().cameraAnimationSpeed = 99.0f;

    g_control_page.pic = make_aircon_icon();
    g_learn_page.pic = make_learn_icon();
    g_slot_page.pic = make_slots_icon();
    g_network_page.pic = make_network_icon();
    g_more_page.pic = make_more_icon();

    add_control_items();
    add_learn_items();
    add_slot_items();
    add_network_items();
    add_more_items();

    (void) g_main_page.addItem(&g_control_page);
    (void) g_main_page.addItem(&g_learn_page);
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

    set_title(g_learn_page, g_air_status.learning ? "学习中" : "学习");
    set_title(g_slot_page,
              "槽位 %d/%d",
              static_cast<int>(g_active_slot + 1U),
              static_cast<int>(g_slot_count));
    set_title(g_network_page,
              (g_transport_status.station_ip[0] != '\0') ? "联网 已连" : "联网 未连");
    set_title(g_more_page, "更多");

    set_title(g_power_item, "电源 %s", g_air_status.power ? "关" : "开");
    set_title(g_temp_up_item, "温度 +  当前%dC", rounded_temp(g_air_status.degrees));
    set_title(g_temp_down_item, "温度 -  当前%dC", rounded_temp(g_air_status.degrees));
    set_title(g_mode_item, "模式 %s", mode_cn(g_air_status.mode));
    set_title(g_fan_item, "风速 %s", fan_cn(g_air_status.fanspeed));
    set_title(g_swing_v_item, "上下摆风 %s", swing_cn(g_air_status.swingv));
    set_title(g_swing_h_item, "左右摆风 %s", swing_cn(g_air_status.swingh));
    set_title(g_sync_item, "同步状态");

    set_title(g_learn_toggle_item, "%s学习", g_air_status.learning ? "停止" : "开始");
    set_title(g_learn_slot_item,
              "槽位 %d/%d %s",
              static_cast<int>(g_active_slot + 1U),
              static_cast<int>(g_slot_count),
              g_air_status.learning ? "学习中" : "就绪");
    set_title(g_learn_slot_next_item, "下个槽位");
    set_title(g_learn_slot_prev_item, "上个槽位");
    set_title(g_learn_reload_item, "加载槽位");

    set_title(g_slot_status_item,
              "当前槽位 %d/%d",
              static_cast<int>(g_active_slot + 1U),
              static_cast<int>(g_slot_count));
    set_title(g_slot_next_item, "下个槽位");
    set_title(g_slot_prev_item, "上个槽位");
    set_title(g_slot_reload_item, "加载槽位");
    set_title(g_slot_sync_item, "同步状态");

    set_title(g_wifi_item, "WiFi %s", yes_no_cn(g_transport_status.station_ip[0] != '\0'));
    set_title(g_mqtt_item, "MQTT %s", yes_no_cn(g_transport_status.mqtt_connected));
    set_title(g_ha_item, "HA %s", ha_state_cn());
    set_title(g_ble_item, "BLE %s", yes_no_cn(g_transport_status.ble_connected));
    set_title(g_network_sync_item, "同步状态");
    set_title(g_reset_wifi_item, "重置网络");
    set_title(g_reset_ble_item, "重置蓝牙");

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
    g_current_page->selectIndex = 0U;
    g_selector.inject(g_current_page);
    g_camera.goDirect(0.0f, 0.0f);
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
}

void confirm_selected()
{
    if ((NULL == g_current_page) || (0U == g_current_page->getItemNum()))
    {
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

    if (selected->getItemNum() > 0U)
    {
        open_selected();
        return;
    }

    LocalUiAction action = action_for_item(selected);
    if ((selected == &g_learn_toggle_item) && g_air_status.learning)
    {
        action = LocalUiAction::StopLearning;
    }
    set_pending_action(action);
}

void process_buttons()
{
    astra_ui_port_poll_buttons();

    if (astra_ui_port_take_event(AstraUiButtonEvent::Next))
    {
        g_selector.goNext();
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Previous))
    {
        g_selector.goPreview();
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Confirm))
    {
        confirm_selected();
    }
    if (astra_ui_port_take_event(AstraUiButtonEvent::Back))
    {
        close_current();
    }
}

void draw_notice()
{
    if ((g_notice_text[0] == '\0') || (static_cast<int32_t>(millis() - g_notice_until_ms) >= 0))
    {
        return;
    }

    std::string text(g_notice_text);
    const float text_width = HAL::getFontWidth(text);
    const float text_height = HAL::getFontHeight();
    const float box_width = (text_width > 114.0f) ? 124.0f : (text_width + 10.0f);
    const float box_height = text_height + 5.0f;
    const float x = (128.0f - box_width) / 2.0f;
    const float y = 20.0f;

    HAL::setDrawType(1U);
    HAL::drawRBox(x, y, box_width, box_height, 2.0f);
    HAL::setDrawType(0U);
    HAL::drawChinese(x + 5.0f, y + text_height, text);
    HAL::setDrawType(1U);
}

void render_ui()
{
    HAL::setFont(astra_ui_port_main_font());
    HAL::canvasClear();
    g_current_page->render(g_camera.getPosition());
    g_selector.render(g_camera.getPosition());
    g_camera.update(g_current_page, &g_selector);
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
        return "重置网络";
    }
    if (0 == strcmp(message, "RESET BLE"))
    {
        return "重置蓝牙";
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
    last_frame_ms_ = millis();
}

void LocalUi::set_profile_slot(uint8_t active_slot, uint8_t slot_count)
{
    g_active_slot = active_slot;
    g_slot_count = (slot_count == 0U) ? kDefaultSlotCount : slot_count;
}

void LocalUi::set_home_assistant_status(const HomeAssistantStatus &status)
{
    g_ha_status = status;
}

LocalUiAction LocalUi::poll(const AirconIrService &ir, const EspAtTransport &transport)
{
    if (!started_)
    {
        begin();
    }

    ir.status(&g_air_status);
    transport.status(&g_transport_status);
    update_dynamic_titles();

    const uint32_t now = millis();
    if (started_ && ((now - last_frame_ms_) >= kUiFrameMs))
    {
        process_buttons();
        if (g_current_page->getType() == "List")
        {
            g_selector.setPosition();
        }
        render_ui();
        last_frame_ms_ = now;
    }

    const LocalUiAction action = g_pending_action;
    g_pending_action = LocalUiAction::None;
    return action;
}

void LocalUi::notify(const char *message)
{
    snprintf(g_notice_text, sizeof(g_notice_text), "%s", translate_notice(message));
    g_notice_until_ms = millis() + kNoticeMs;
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
