# Renesas_IRremote

Smart RA4M2 infrared remote with OLED UI, device learning and Home Assistant integration.

Firmware for an RA4M2-based IR learning and transmission board. The board uses an onboard ESP-AT module for WiFi TCP, BLE GATT, and MQTT, and is intended to be managed primarily from Home Assistant.

## Features

- Learn IR frames from an onboard IR receiver
- Transmit air-conditioner IR commands using IRremoteESP8266
- Store 20 independent A/C or generic-device slots, with up to 30 dynamically named learned keys per generic device
- WiFi AP/TCP control via ESP-AT
- BLE GATT control via ESP-AT
- Home Assistant MQTT Discovery integration for climate, learning, and advanced A/C options
- W25Q64 QSPI restore for independent A/C and generic-device slots, with legacy-layout migration
- SSD1306 OLED status UI with three-button learning, A/C control, network, and sync menus
- JSON line protocol shared by WiFi and BLE
- e2studio, VSCode, and command-line CMake build support

## Hardware

Target MCU: `R7FA4M2AC3CFP`

The current board has the IR and ESP-AT peripherals onboard. The firmware uses these default resources:

| Function | RA4M2 pin | FSP instance | Notes |
| --- | --- | --- | --- |
| IR receive | `P005` | `g_ir_rx_irq` / ICU IRQ10 | Both-edge external interrupt |
| IR transmit carrier | `P115` | `g_ir_tx_gpt` / GPT4 GTIOCA | 38 kHz PWM |
| ESP-AT UART RX | `P601/RXD9` | `g_esp_uart` / SCI9 | 115200 8N1 |
| ESP-AT UART TX | `P602/TXD9` | `g_esp_uart` / SCI9 | 115200 8N1 |
| OLED MOSI | `P109` | `g_oled_spi` / SPI0 MOSI | SSD1306 4-wire SPI |
| OLED CLK | `P111` | `g_oled_spi` / SPI0 RSPCK | SSD1306 4-wire SPI |
| OLED CS | `P112` | `g_oled_spi` / SPI0 SSL0 | Active low |
| OLED DC | `P113` | GPIO output | Data/command select |
| OLED RES | `P114` | GPIO output | Reset |
| Key Select | `P400` | GPIO input | Active low |
| Key Confirm | `P401` | GPIO input | Active low |
| Key Back | `P402` | GPIO input | Active low |
| W25Q64 QSPCLK | `P500` | `g_qspi0` / QSPI0 QSPCLK | Profile flash |
| W25Q64 QSSL | `P501` | `g_qspi0` / QSPI0 QSSL | Active low |
| W25Q64 QIO0 | `P502` | `g_qspi0` / QSPI0 QIO0 | Data 0 |
| W25Q64 QIO1 | `P503` | `g_qspi0` / QSPI0 QIO1 | Data 1 |
| W25Q64 QIO2 | `P504` | `g_qspi0` / QSPI0 QIO2 | Data 2 |
| W25Q64 QIO3 | `P505` | `g_qspi0` / QSPI0 QIO3 | Data 3 |

Default local network names:

- WiFi AP: `RA4M2_IR`, password `12345678`
- TCP server: `192.168.4.1:8765`
- BLE device name: `RA4M2_IR`

## Requirements

- Renesas e2studio with FSP 6.4.0
- ARM GNU toolchain
- CMake 3.20+
- Ninja
- `third_party/IRremoteESP8266`

Clone the third-party IR library after cloning this repository:

```sh
cd Renesas_IRremote
mkdir -p third_party
git clone https://github.com/crankyoldgit/IRremoteESP8266.git third_party/IRremoteESP8266
```

`third_party/IRremoteESP8266` is intentionally not committed to this repository.

## Build

### e2studio

1. Import this repository with `File -> Import -> Existing Projects into Workspace`.
2. Open `configuration.xml`.
3. Generate FSP content if e2studio asks for it.
4. Build the `Renesas_IRremote` project.

Typical e2studio output:

```text
build/cmake.arm.debug.R7FA4M2AC/Renesas_IRremote.elf
build/cmake.arm.debug.R7FA4M2AC/Renesas_IRremote.srec
```

### Command Line

The default preset expects `arm-none-eabi-*` tools under `/usr/bin`:

```sh
cmake --preset Debug
cmake --build --preset Debug
```

Output:

```text
build/App/Renesas_IRremote.elf
build/App/Renesas_IRremote.srec
```

If your toolchain is elsewhere, configure explicitly:

```sh
cmake -S . -B build/App -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/gcc.cmake" \
  -DARM_TOOLCHAIN_PATH="/path/to/arm-none-eabi/bin" \
  -DCMAKE_BUILD_TYPE=Debug

cmake --build build/App
```

## Configuration

Board-level pins and default app parameters are kept in `src/app/app_board_config.h`.
FSP peripheral setup is stored in `configuration.xml` and generated into `ra_gen/`.

Deployment WiFi and MQTT broker settings should be placed in an untracked
`src/app/app_user_config.h`. Start from `src/app/app_user_config.example.h`.
MQTT client ID, base topic, Home Assistant device name, and entity object IDs
are generated at runtime from the RA4M2 unique ID, so the same firmware image
can be flashed to multiple physical boards.

Example values for a local deployment:

```c
#define APP_WIFI_STA_SSID "ZHENG"
#define APP_WIFI_STA_PASSWORD "00000000"
#define APP_MQTT_HOST "mod.xjtumc.com"
#define APP_MQTT_PORT 11883
#define APP_MQTT_USERNAME "ra4m2"
#define APP_MQTT_PASSWORD "ra4m2"
#define APP_HA_AUTO_CONNECT_WIFI 1
```

For a board whose generated short ID is `1a2b3c4d`, the firmware uses:

```text
MQTT client ID: ra4m2_ir_1a2b3c4d
MQTT base topic: ra4m2_ir/1a2b3c4d
HA device name: ra4m2_ir_1a2b3c4d
HA A/C discovery name: ac1
HA object ID prefix: ra4m2_ir_1a2b3c4d_ac1
```

The default discovery names are ASCII so Home Assistant creates predictable
entity IDs. The Lovelace template supplies Chinese card labels, and the devices
can still be renamed in HA to user-facing names such as `客厅空调`, `卧室1空调`,
and `卧室2空调`.

The main build switches are:

```text
IRREMOTE_RA4M2_USE_IRQ_RECV=ON
IRREMOTE_RA4M2_USE_GPT_SEND=ON
IRREMOTE_RA4M2_RECV_DEMO=OFF
IRREMOTE_RA4M2_SEND_DEMO=OFF
```

## Flash and Debug

Use e2studio, Renesas Flash Programmer, J-Link tooling, or pyOCD with the generated `.elf`/`.srec`.

pyOCD example:

```sh
pyocd gdbserver --config pyocd.yaml --elf build/App/Renesas_IRremote.elf --persist -M halt
```

Then connect with:

```sh
arm-none-eabi-gdb build/App/Renesas_IRremote.elf
```

## App Protocol

WiFi and BLE use newline-delimited JSON. Home Assistant uses MQTT discovery and
topics under the generated `ra4m2_ir/<short_id>` base topic. See
[APP_PROTOCOL.md](APP_PROTOCOL.md) for command, response, and MQTT topic
details.

A Chinese Home Assistant dashboard template is available at
`home_assistant/ra4m2_ir_living_room_dashboard_zh.yaml`.
Its single remote view automatically switches the top control between the A/C
card and `custom:universal-remote-card` according to the active slot type. The
generic remote has exactly 30 controls without a colored-key section: tap a
learned key to send it and hold a key to start learning it. It uses the card's
built-in circle pad and standard volume, channel and numeric buttons, with a
complete `0` through `9` keypad. Except for the circle pad, controls share a
fixed three-column aligned grid. In the slot grid, a tap switches the active
slot and a hold starts A/C learning for that slot. Device type is selected in
the slot section; the top remote only displays the active type.

## Local OLED UI

The local UI is implemented with `third_party/oled-ui-astra`. The main page is
a horizontal tile menu with A/C, Device, Slots, Network, and More pages.
The tile titles update with the current temperature, learning state, active
slot, and network state.

The three buttons are:

- Select: move to the previous item.
- Confirm: run the selected command or enter the selected page. Hold it to return to the parent page.
- Back: move to the next item.

The A/C page shows the active slot, learned state, power, temperature, mode,
fan, swing, and sync actions. The Slots page handles slot switching and device
type selection; confirming the A/C type starts learning immediately, and
confirming the active slot again stops it. Network shows WiFi, MQTT, Home
Assistant, and BLE status plus sync/reset actions. More covers `turbo`,
`quiet`, `econo`, `light`, `filter`, `clean`, `beep`, and `ifeel`.
The Device page displays the active generic-device type without changing it
and provides per-key learning for `TV`, `set-top box`, `audio`, `fan`, and
`other` slots. Every logical slot keeps its own 30-key bank, so two devices of
the same type remain independent. Recognized protocols use the matching
IRremoteESP8266 sender and unknown protocols fall back to the captured raw
waveform. Device metadata and every key are stored in separate W25Q64 sectors.
Successful local A/C changes send IR, save the W25Q64 profile, and publish the
same state/profile updates used by Home Assistant.
Home Assistant discovery also creates the generic device type selector, up to
30 dynamically named send buttons, and learned/learning status sensors. The
Chinese dashboard template keeps A/C, generic-device, slot, and network controls
in one view and switches the top remote automatically with the active slot type.
The `diag` response includes local UI readiness, OLED SPI error counters, and
button event counters for board bring-up.
The Chinese OLED font is generated from `src/app/astra_ui_font.map`; update the
map before adding new Chinese UI text.

## Companion App

The Flutter project `ir_remote_app` can still be used for commissioning and
debugging over BLE or WiFi, but Home Assistant is now the primary control UI.

## License

This project includes LGPL-2.1 licensed IRremoteESP8266 code as an external checkout. See [LICENSE](LICENSE) and `third_party/IRremoteESP8266/LICENSE.txt`.
