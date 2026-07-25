# RA4M2 IR Remote App Protocol

本工程默认分支在 `IRREMOTE_RA4M2_SEND_DEMO=OFF` 且
`IRREMOTE_RA4M2_RECV_DEMO=OFF` 时进入 App 主循环：

```text
hal_entry -> RemoteController -> EspAtTransport + AirconIrService
```

## 硬件串口

- RA4M2 `P601/RXD9` 接 ESP32-C3-MINI `TXD`
- RA4M2 `P602/TXD9` 接 ESP32-C3-MINI `RXD`
- 默认波特率：`115200`
- SCI9 pin mux 已在当前 FSP 生成的 `ra_gen/pin_data.c` 中配置为
  `IOPORT_PERIPHERAL_SCI1_3_5_7_9`

## ESP-AT 初始化

固件启动后会通过 SCI9 发送一组 AT 命令：

- `AT`
- `ATE0`
- `AT+CWMODE=3`
- `AT+CWSAP="RA4M2_IR","12345678",5,3`
- `AT+CIPMUX=1`
- `AT+CIPSERVER=1,8765`
- `AT+CIFSR`
- `AT+BLEINIT=0`
- `AT+BLEINIT=2`
- `AT+BLENAME="RA4M2_IR"`
- `AT+BLEGATTSSRVCRE`
- `AT+BLEGATTSSRVSTART`
- `AT+BLEGATTSCHAR?`
- `AT+BLEADVSTOP`
- `AT+BLEADVDATAEX="RA4M2_IR","A002","5241344D325F4952",1`
- `AT+BLEADVSTART`

WiFi TCP server 默认端口是 `8765`。BLE 使用 ESP-AT 默认 GATT server，
MCU 解析 `+WRITE:` 事件，回复使用 `AT+BLEGATTSNTFY`。App 优先使用
ESP-AT 默认服务/特征：

- Service UUID: `0xA002`
- Write characteristic: `0xC304`
- Notify characteristic: `0xC305`
- Indicate fallback: `0xC306`

`AT+BLEINIT=0` 和 `AT+BLEADVSTOP` 只是为了清理 ESP32-C3 可能残留的上一次
状态；如果 ESP-AT 返回 `ERROR`，固件不会把这两条计入诊断错误。App 端会
接受标准 16-bit UUID 和完整 Bluetooth base 128-bit UUID 两种形式。

固件启动时会用 `AT+BLEGATTSCHAR?` 读取 ESP-AT GATT 表，并根据 UUID
自动更新运行时 index：`0xC304` 用作 App 写入，`0xC305` 用作通知。默认
index 和板级参数在 `src/app/app_board_config.h` 中维护。当前硬件红外配置为：

- 红外接收头：`P005` / `BSP_IO_PORT_00_PIN_05` / ICU `IRQ10`
- 红外发射头：`P115` / `BSP_IO_PORT_01_PIN_15` / GPT4 `GTIOCA`

## Home Assistant / MQTT

固件可以通过 ESP-AT 的 MQTT 命令直接接入 Home Assistant。真实 WiFi 和
MQTT broker 参数不要写进公共源码，建议复制
`src/app/app_user_config.example.h` 为本地的
`src/app/app_user_config.h`。同一套固件可以烧录到多块板子，设备身份由
RA4M2 芯片唯一 ID 自动生成，不需要为每块板手动改 client id、base topic
或 HA object id。

```c
#define APP_WIFI_STA_SSID "ZHENG"
#define APP_WIFI_STA_PASSWORD "00000000"
#define APP_MQTT_HOST "mod.xjtumc.com"
#define APP_MQTT_PORT 11883
#define APP_MQTT_USERNAME "ra4m2"
#define APP_MQTT_PASSWORD "ra4m2"
#define APP_HA_AUTO_CONNECT_WIFI 1
```

固件会把唯一 ID 做成 8 位短 ID。假设短 ID 为 `1a2b3c4d`，运行时身份为：

```text
MQTT client id: ra4m2_ir_1a2b3c4d
MQTT base topic: ra4m2_ir/1a2b3c4d
HA device name: ra4m2_ir_1a2b3c4d
HA A/C discovery name: ac1
HA object id prefix: ra4m2_ir_1a2b3c4d_ac1
```

HA 发现三块板后会出现三个不同设备。默认 discovery 名称保持 ASCII，是为了
让 HA 创建稳定可预测的 entity_id；中文显示由 Lovelace 页面和 HA 重命名完成。
用户在 Home Assistant 里把设备改名为 `客厅空调`、`卧室1空调`、`卧室2空调`
即可，不需要重新编译固件。当前固件实现了单空调 `ac/1`，topic 已按
`ac/<index>` 设计，后续扩展一块板子绑定多个空调时可以继续增加 `ac/2`、
`ac/3`。

启动后，当 `wifi.station_ip` 有值且 `APP_MQTT_HOST` 非空时，固件会连接
MQTT broker，发布遗嘱/在线状态：

```text
ra4m2_ir/<short_id>/status = online/offline
```

并向 Home Assistant Discovery 发布：

- `climate.ra4m2_ir_<short_id>_ac1`：中文空调主控实体，负责开关、模式、温度、
  风速、上下扫风
- `switch` 实体：`静音模式`、`强劲模式`、`节能模式`、`显示灯光`、`滤网`、
  `自清洁`、`蜂鸣提示`、`体感模式`
- `switch` 实体：`学习红外`，用于在 HA 中开始/停止学习
- `select` 实体：`左右扫风`
- `button` 实体：`同步状态`、`重连 WiFi`、`重启配网`
- 设备实体：当前槽位设备类型下拉框（空调、电视、机顶盒、音响、风扇、其他）、
  设备名称、`新增按键`、最多 30 个动态发送按钮及对应的按键名称输入框，
  以及已学习按键、学习状态和最后操作传感器
- 槽位实体：`当前槽位` 下拉选择、`学习槽位1` 到 `学习槽位20` 按钮、
  `当前槽位类型`、`槽位1协议` 到 `槽位20协议`、`槽位数量` 和 `槽位学习中`
  诊断状态。每个槽位协议传感器对空调显示协议名，对通用设备显示设备名称；
  未配置时显示 `未学习`
- 诊断实体：`已学习遥控器`、`红外协议`、`最后红外帧`、`WiFi 地址`、
  `MQTT 已连接`

HA 命令 topic：

```text
<base>/ac/1/mode/set          off|auto|cool|heat|dry|fan_only
<base>/ac/1/power/set         ON|OFF
<base>/ac/1/temperature/set   16..30
<base>/ac/1/fan/set           自动|最小|低|中|中高|高|最大
<base>/ac/1/swingv/set        关闭|自动|最高|偏高|中上|中间|偏低|最低
<base>/ac/1/swingh/set        关闭|自动|最左|左|中间|右|最右|广角
<base>/ac/1/<flag>/set        ON|OFF
<base>/ac/1/json/set          一段完整或局部 ac_set JSON
<base>/learn/set              ON|OFF
<base>/action/sync/set        PRESS
<base>/action/wifi_reset/set  PRESS
<base>/action/ble_reset/set   PRESS
<base>/profile/active_slot/set      槽位1..槽位20
<base>/profile/slot/<n>/learn/set   PRESS，其中 n=1..20，仅用于空调槽位
<base>/device/type/set              空调|电视|机顶盒|音响|风扇|其他
<base>/device/command/<key>/send    PRESS
<base>/device/command/<key>/learn   PRESS
```

其中 `<flag>` 包括 `quiet`、`turbo`、`econo`、`light`、`filter`、
`clean`、`beep`、`ifeel`。`json/set` 可用于高级调试或自动化，例如：

```json
{"kind":"ac_set","protocol":"COOLIX48","model":-1,"power":true,"mode":"cool","degrees":26,"fanspeed":"auto","turbo":false}
```

状态 topic 会由固件保留发布，HA 命令、本机 OLED 按键学习/控制、BLE/TCP
学习/控制都会回写同一组状态：

```text
<base>/ac/1/state
<base>/ac/1/attributes
<base>/ac/1/profile
<base>/ac/1/mode/state
<base>/ac/1/power/state
<base>/ac/1/temperature/state
<base>/ac/1/fan/state
<base>/ac/1/swingv/state
<base>/ac/1/swingh/state
<base>/ac/1/<flag>/state
<base>/ac/1/profile_valid/state
<base>/ac/1/protocol/state
<base>/ac/1/last_frame/state
<base>/learn/state
<base>/network/wifi_ip/state
<base>/network/mqtt/state
<base>/profile/active_slot/state
<base>/profile/active_type/state
<base>/profile/slot_count/state
<base>/profile/slot_learning/state
<base>/profile/slot/<n>/protocol/state
<base>/device/type/state
<base>/device/name/state
<base>/device/learned_count/state
<base>/device/learned/state
<base>/device/learning/state
<base>/device/last_action/state
<base>/device/button/<n>/learned
<base>/device/button/<n>/protocol
<base>/device/button/<n>/name/state
<base>/event
<base>/error
```

命令执行和红外发射优先完成；最新状态快照由主循环逐条发布。每轮最多发布一个
后台 topic，有新 MQTT 控制包时暂停后台发布，新操作会覆盖尚未发完的旧快照，
避免状态积压阻塞 OLED、红外接收或下一条红外发送。

`<base>/ac/1/profile` 是固件发布的 retained profile，内容是扁平的
`ac_profile` JSON。学习成功、HA 控制成功、BLE/TCP 控制成功后都会更新它，
同时也会写入板载 W25Q64。如果收到的 retained profile 中 `valid=false`，
固件会清空当前内存中的空调 profile 并发布状态，不会发射红外。

本地 W25Q64 从末尾向前分配独立的 4KB sector。新版布局保留旧版区域并为
20 个逻辑设备槽位分配固定的 32-sector 块：

```text
layout index 0..110:   旧版数据，只在首次升级迁移时读取
layout index 111..112: 新版布局 A/B 标记
layout index 113..114: WiFi 配置 A/B
layout index 115..127: 预留
layout index 128..767: 20 个设备槽位，每槽位 32 个 sector

device base = 128 + logical_slot * 32
base + 0..1: 设备描述或空调 profile A/B
base + 2..31: 通用设备按键 1..30
layout index n offset: 0x007FF000 - n * 0x1000
```

每个 sector 内保存 `magic/version/sequence/length/crc32 + JSON`。设备描述和
空调 profile 使用 A/B 交替写入；通用设备按键地址包含逻辑槽位号，因此两个
电视槽位不会再共享或覆盖按键。首次运行新版固件时会先把旧槽位 1..4 迁移到
新版独立区域，迁移完成标记最后写入，过程中断电后可以重新执行。板子
启动时会先从 W25Q64 恢复 profile；如果 broker 里还有 retained profile，
重连 MQTT 后也会订阅 `<base>/ac/1/profile` 并恢复/回写本地 flash。恢复
profile 只更新内部状态，不会发射红外，因此重启后可以在 Home Assistant 和
本机 UI 中继续显示并控制上一次学习到的空调。

## OLED 本机 UI

本机 OLED UI 使用 `third_party/oled-ui-astra` 实现，和 Home Assistant 共享
空调全部属性、当前槽位与类型、学习状态、通用设备按键名称/协议和最后操作：

- 主界面是横向磁贴菜单：`空调`、`设备`、`槽位`、`联网`、`更多`，磁贴标题
  会随当前温度、通用设备已学习按键数、槽位和联网状态动态变化。
- `Select`：固定移动到上一项。
- `OK/Confirm`：短按执行当前命令或进入当前页面，长按返回上一级页面。
- `Back`：固定移动到下一项。
- `空调` 页面显示当前槽位、开关、温度、模式、风速、上下/左右摆风和同步，
  不再提供学习入口。
- `设备` 页面只读显示当前通用设备类型，最多逐个学习 30 个按键；类型不能在
  此页面修改，学习一个按键后立即增加一项，名称可由 HA 修改。
- `槽位` 页面包含 20 个槽位。第一次确认切换槽位，再次确认进入设备类型页；
  类型页可明确选择空调、电视、机顶盒、音响、风扇或其他，并要求再次确认。
  选择与当前相同的类型不会清空数据；更换设备类型会创建新的设备代次，使旧
  按键立即失效。空调类型第二次确认后立即开始学习，再次确认当前槽位可停止；
  其他设备按键仍在 `设备` 页面逐个学习，槽位选择本身不会写入或覆盖设备数据。
- `联网` 页面显示 WiFi/MQTT/Home Assistant/BLE 状态，并提供同步、WiFi
  重置和 BLE 重置。
- `更多` 页面提供 `turbo`、`quiet`、`econo`、
  `light`、`filter`、`clean`、`beep`、`ifeel`。

除学习、网络页、同步和重置外，菜单里的空调控制项都会生成一条内部
`ac_set`，再调用同一套 IRremoteESP8266 发射路径。成功后固件会：

1. 发射红外；
2. 广播 `kind=ir_tx`；
3. 写入 W25Q64 profile sector；
4. 发布 `<base>/ac/1/profile` retained profile；
5. 发布 Home Assistant 状态 topic。

如果还没有学习到可用空调 profile，本地控制不会发射红外，OLED 会用中文
提示“请先学习”。页面切换、选择框和磁贴移动使用 astra 的动画。

BLE 和 TCP 输入都按结尾 `\n` 分帧。App 可能因为 BLE MTU 较小把一条 JSON
命令拆成多次 GATT write，MCU 会缓存分片，直到收到带 `\n` 的最后一片后
再交给上层处理。MCU 通过 BLE 返回 JSON 时也会按
`APP_BLE_NOTIFY_CHUNK_SIZE` 分片发送，App 同样按 `\n` 重组成完整 JSON。
BLE 输入只接受配置的 write characteristic index；ESP-AT 在开启通知时可能
产生 CCCD/descriptor 写入事件，固件会忽略这些非命令写入，避免污染 JSON
命令缓存。
如果 TCP 或 BLE 一次输入里带了连续多条 JSON，固件会尽量按同一个连接继续
处理后续以 `{` 开头的换行分帧 payload；App 端也会串行发送命令，降低粘包
和 ESP-AT busy 的概率。

## FSP 红外外设配置

当前固件默认使用硬件闭环需要的两组 FSP 实例，不再用 SysTick 采样接收，也
不在发送载波期间用 CPU 翻转 GPIO：

- `g_ir_rx_irq`: `Input -> External IRQ (r_icu)`
  - Channel: `10`
  - Pin: `P005`
  - Trigger: `Both Edge`
  - Callback: `irremote_ra4m2_recv_external_irq_callback`
  - Digital filter: enabled, `PCLK / 8`
  - Interrupt priority: `2`
- `g_ir_tx_gpt`: `Timers -> Timer, General PWM (r_gpt)`
  - Channel: `4`
  - Pin: `P115`, `GTIOCA`
  - Mode: `Saw-wave PWM`
  - Period unit: `Hertz`
  - Period: `38000`
  - Duty cycle: `50`
  - `GTIOCA Output Enabled`: `true`
  - Stop level: `Low`
  - Timer callback/interrupt: disabled

构建开关：

```sh
-DIRREMOTE_RA4M2_USE_IRQ_RECV=ON
-DIRREMOTE_RA4M2_USE_SYSTICK_RECV=OFF
-DIRREMOTE_RA4M2_USE_GPT_SEND=ON
```

生成内容应包含 `ra/fsp/src/r_icu/r_icu.c`、`ra/fsp/src/r_gpt/r_gpt.c`，
`ra_gen/common_data.*` 里的 `g_ir_rx_irq`，以及 `ra_gen/hal_data.*` 里的
`g_ir_tx_gpt`。`ra_gen/pin_data.c` 中 `P115` 生成的
`IOPORT_PERIPHERAL_GPT1` 是该脚的 PFS 功能选择枚举名；实际 GPT 通道以
`g_ir_tx_gpt_cfg.channel = 4` 和 `configuration.xml` 的 `gpt4.gtioca.p115`
为准。

## JSON 命令

所有 payload 都是单行 UTF-8 JSON，以 `\n` 结束。WiFi TCP 和 BLE GATT
共用同一套 payload。

查询状态：

```json
{"kind":"get_state"}
```

查询固件诊断配置：

```json
{"kind":"diag"}
```

查询电视等通用红外设备状态：

```json
{"kind":"device_get_state"}
```

设置设备类型：

```json
{"kind":"device_set_type","device_type":"tv"}
```

设备类型支持 `tv`、`set_top_box`、`audio`、`fan`、`other`，也接受 Home
Assistant 使用的中文名称。学习和发送通用设备按键：

```json
{"kind":"device_learn","key":"power"}
{"kind":"device_send","key":"power"}
{"kind":"device_clear","key":"power"}
```

`key` 支持 `power`、`mute`、`volume_up`、`volume_down`、`channel_up`、
`channel_down`、`up`、`down`、`ok`、`back`，以及 `button_11` 到
`button_30`。学习成功后，识别出的协议、
数值和原始波形会一起保存；发送时可在协议发送失败时回退到原始波形。

开始学习一帧红外：

```json
{"kind":"learn_start"}
```

停止学习：

```json
{"kind":"learn_stop"}
```

连接路由器：

```json
{"kind":"wifi_set","ssid":"your-ap","password":"your-password"}
```

固件收到 `wifi_set` 后会发送 `AT+CWJAP`，随后定时查询 `AT+CIFSR`。
普通状态响应里的 `wifi.station_ip` 是 ESP32-C3 在局域网中的 IP；
`wifi.ap_ip` 是 SoftAP 地址。固件检测到 `ap_ip` 或 `station_ip` 变化时
会自动广播一次 `kind=state`。`kind=wifi_connecting` 只表示开发板已经开始
执行连接流程，最终是否入网以随后状态里的 `wifi.station_ip` 为准。

重置 WiFi 或 BLE：

```json
{"kind":"wifi_reset"}
{"kind":"ble_reset"}
```

设置并发射空调状态：

```json
{
  "kind": "ac_set",
  "protocol": "COOLIX48",
  "model": -1,
  "power": true,
  "mode": "cool",
  "degrees": 26,
  "celsius": true,
  "fanspeed": "auto",
  "swingv": "off",
  "swingh": "off",
  "quiet": false,
  "turbo": false,
  "econo": false,
  "light": false,
  "filter": false,
  "clean": false,
  "beep": false,
  "sleep": -1,
  "clock": -1,
  "command": 0,
  "ifeel": false,
  "sensor_temperature": -100.0
}
```

## JSON 响应

学习完成时广播：

```json
{
  "kind": "ir_rx",
  "learning": false,
  "frame": {
    "protocol": "COOLIX48",
    "bits": 48,
    "value_hex": "0xb24dbf40d02f",
    "rawlen": 101,
    "overflow": false
  },
  "ac": {
    "valid": true,
    "protocol": "COOLIX48",
    "model": -1,
    "power": true,
    "mode": "cool",
    "degrees": 26.0,
    "celsius": true,
    "fanspeed": "auto",
    "swingv": "off",
    "swingh": "off",
    "quiet": false,
    "turbo": false,
    "econo": false,
    "light": false,
    "filter": false,
    "clean": false,
    "beep": false,
    "sleep": -1,
    "clock": -1,
    "command": 0,
    "ifeel": false,
    "sensor_temperature": -100.0
  },
  "wifi": {
    "ap_ip": "192.168.4.1",
    "station_ip": "192.168.1.37"
  }
}
```

发射完成时返回 `kind=ir_tx`，普通查询返回 `kind=state`。固件只有在
`IRac::sendAc()` 成功后才提交新的空调状态；如果 `ac_set` 返回 `kind=error`，
后续 `state/get_state` 仍保持上一次已确认状态。

诊断响应示例：

```json
{
  "kind": "diag",
  "protocol_version": 1,
  "app_mode": "remote_controller",
  "transport": {
    "uart_baud": 115200,
    "tcp_port": 8765,
    "ble_service_index": 1,
    "ble_write_char_index": 5,
    "ble_notify_char_index": 6,
    "ble_notify_chunk_size": 20,
    "at": {
      "error_count": 0,
      "last_error_command": "",
      "last_result": "OK"
    },
    "mqtt": {
      "connected": true,
      "status_version": 2
    }
  },
  "ir": {
    "rx_pin": "BSP_IO_PORT_00_PIN_05",
    "tx_pin": "BSP_IO_PORT_01_PIN_15",
    "recv_backend": "external_irq",
    "send_backend": "gpt_pwm",
    "recv_buffer_size": 1024,
    "recv_timeout_ms": 50
  },
  "ui": {
    "started": true,
    "oled_ready": true,
    "spi_open": true,
    "init_count": 1,
    "spi_write_count": 42,
    "spi_error_count": 0,
    "spi_timeout_count": 0,
    "last_spi_error": "0x00000000",
    "keys": {
      "next": 3,
      "previous": 1,
      "confirm": 2,
      "back": 1
    }
  },
  "wifi": {
    "ap_ip": "192.168.4.1",
    "station_ip": "192.168.1.37"
  },
  "home_assistant": {
    "enabled": true,
    "mqtt_configured": true,
    "discovery_published": true,
    "subscriptions_ready": true,
    "profile_restored": true,
    "base_topic": "ra4m2_ir/1a2b3c4d"
  },
  "profile_store": {
    "enabled": true,
    "ready": true,
    "restored": true,
    "last_save_ok": true,
    "jedec_id": "0xef4017",
    "load_count": 1,
    "save_count": 2,
    "last_error": ""
  }
}
```

## 实机联调顺序

1. 刷入 `Renesas_IRremote/build/App/Renesas_IRremote.srec`。
2. 确认 ESP32-C3-MINI 已烧录官方 ESP-AT 固件，串口为 `115200`，接线为
   RA4M2 `P601/RXD9 <- ESP TXD`、`P602/TXD9 -> ESP RXD`。
3. 准备本地 `src/app/app_user_config.h`，填入 WiFi、MQTT host、port、
   username、password。不要为每块板修改 client id、base topic 或 HA object id。
4. Home Assistant 启用 MQTT 集成后重启或重新加载 MQTT，刷入固件并等待
   OLED `Network` 页显示 WiFi 地址且 `MQTT ON`。如果 OLED 不亮，先查
   `diag.ui.oled_ready`、`diag.ui.spi_open`、`diag.ui.spi_error_count`
   和 `diag.ui.spi_timeout_count`。
5. 在 Home Assistant 中确认每块板分别出现一个 `ra4m2_ir_<短ID>`
   设备，并包含对应 `climate`、学习开关、高级功能、槽位、按钮和诊断实体。
6. 在 HA 中把三个设备分别重命名为 `客厅空调`、`卧室1空调`、`卧室2空调`。
   如果需要自定义仪表盘，可复制
   `home_assistant/ra4m2_ir_living_room_dashboard_zh.yaml`，按文件开头说明
   替换 `SHORT_ID` 和实体 ID。
7. 打开 `学习红外`，用真实空调遥控器对准接收头发一帧，确认 HA climate
   状态更新，`<base>/ac/1/profile` 有 retained 消息，并且 `diag` 里的
   `profile_store.last_save_ok` 为 `true`。
8. 在 HA 中调温度、模式、风速、摆风和高级开关，确认真实空调响应。
9. 再用 OLED 菜单调温度、模式或风速，确认真实空调响应，并确认 HA 中状态
   同步变化。
10. 重启板子，确认它先能从 W25Q64 恢复状态，重新连上 MQTT 后仍保持同步。
11. Flutter App 仍可作为 BLE/WiFi 诊断工具。如果 HA 未出现实体，可先用 App
   查询 `diag`，检查 `mqtt.connected`、`discovery_published` 和
   `subscriptions_ready`。如果按键无响应，按下三个按键后检查
   `diag.ui.keys.next/previous/confirm/back` 是否增加。

## 构建

从固件项目目录构建 App 固件：

```sh
cd Renesas_IRremote
cmake --preset Debug
cmake --build --preset Debug
```

输出：

```text
Renesas_IRremote/build/App/Renesas_IRremote.elf
Renesas_IRremote/build/App/Renesas_IRremote.srec
```
