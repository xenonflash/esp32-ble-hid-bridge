<div align="center">

**English** | [简体中文](README.zh-CN.md)

# ESP32 BLE HID Bridge

### Give your AI a pair of hands for any Bluetooth device 🤖🖐️

A tiny ESP32-C3 round-screen board = **a programmable BLE keyboard + mouse**.
Your AI sends one HTTP command and it types, clicks and swipes on the target device — like a physical keyboard and mouse sitting next to it.

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-ESP32--C3-red.svg)]()
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5-green.svg)]()
[![API](https://img.shields.io/badge/API-HTTP%20%2B%20USB%20Serial-orange.svg)]()
[![AI Ready](https://img.shields.io/badge/AI-curl%20%2F%20self--documenting-purple.svg)]()

<img src="docs/screenshots/kbd.png" width="220" alt="keyboard"> <img src="docs/screenshots/wifi_main.png" width="220" alt="wifi"> <img src="docs/screenshots/kbd_extra.png" width="220" alt="extra keys">

</div>

---

## 💡 Why this exists

AI agents are great at writing code, but they can barely touch the devices around you: your phone, tablet, another laptop, a TV box…
ADB? Needs developer mode. A remote-control app? Install it on every device. An emulator? Can't reach real hardware.

This board sidesteps all software integration — to the target device it is just a regular Bluetooth keyboard and mouse:

- 🎯 **Zero intrusion on the target**: no root, no app, no debug port. Any device that supports Bluetooth keyboards/mice (phones, tablets, PCs) works after a one-time pairing
- 🧠 **Self-documenting for AI**: `curl http://<device-ip>/` returns the full API reference (Markdown). The AI reads it and knows what to do
- 🕹️ **Usable by humans too**: on-device touchscreen keyboard / touchpad / Wi-Fi setup; works as a keyboard and mouse even without a computer or network
- 📡 **Two control channels**: LAN HTTP API (port 80) and a USB serial JSON protocol — if Wi-Fi is down, USB still works
- 🪶 **Ridiculously light**: no LVGL, fully hand-drawn UI; 1.06 MiB firmware, ~93 KB free heap with BLE + Wi-Fi + HTTP + UI all running
- 🔐 **One-time access code**: a 6-digit code regenerated on every boot and every Wi-Fi connection; the API is closed by default on your LAN

## 🤖 Get your AI going in 30 seconds

1. Flash the firmware and pair `ESP32 KB Mouse` on the target device
2. On the board's `WIFI` page tap `SCAN`, pick your network and type the password on the on-screen keyboard; note the IP and 6-digit `ACCESS CODE` shown on the home page
3. Hand both to your AI:

> The device is at `http://192.168.1.50`, access code `482913` (header `X-API-Token`).
> First `curl` its API docs, then on the target device… (type some text / open Settings / scroll to the bottom / double-click the icon)

```bash
# What the AI usually does first: read the docs + check the BLE link
curl -s http://192.168.1.50/
curl -s -H "X-API-Token: 482913" http://192.168.1.50/status

# Then it just sends commands
curl -s -H "X-API-Token: 482913" -d '{"cmd":"text","text":"hello from AI"}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"key","key":"c","mods":["ctrl"]}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"mouse","action":"click","button":"left"}' http://192.168.1.50/cmd
```

Prefer a CLI over raw curl? `pc/hidctl.py` uses only the Python standard library:

```bash
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 text "hello"
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 click left
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 key ctrl+c
```

> When the board is plugged into the controlling computer, the same protocol is available over USB serial (no token needed): `python3 pc/hidctl.py status`, `text "hi"`, `key ctrl+c`, `click`, `move 200 -50`, …

## ✨ Highlights

- **Composite BLE HID**: keyboard (6KRO) + mouse (5 buttons + wheel) + Consumer Control media keys in one device
- **Three-mode round-screen UI**
  - `KBD`: QWERTY on-screen keyboard + 3×3 numeric/symbol keypad pages (covers all ASCII symbols) + an `EXTRA KEYS` sub-page (volume/play/prev/next, Android Back/Home/Menu/Search, keyboard Home, `Ctrl+Alt+Del`, `Win+L`, `Alt+Tab`)
  - `PAD`: touchpad with pointer acceleration — tap to click, tap-then-touch-and-slide to drag, `R` / `▲` / `▼` buttons for right click and scrolling
  - `WIFI`: home page with big single-line IP + one-time code, scan sub-page, plain-text password page; remembers the last network, reconnects on boot and after link loss
- **Key preview banner**: pressing any key pops its character up at the top of the screen, so your finger never hides what you pressed
- **Made for the round screen**: three curved arc mode tabs, bottom-arc space bar and back button; everything is hand-drawn — no LVGL, no heap-allocated UI buffers
- **Designed for AI**: public `GET /` docs endpoint, one JSON command protocol shared by serial and HTTP, machine-readable `--json` output

## 📸 Screenshots

| Keyboard | Key preview | Numeric keypad | Extra keys |
|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/kbd.png) | ![](docs/screenshots/kbd_pressed.png) | ![](docs/screenshots/kbd_digits.png) | ![](docs/screenshots/kbd_extra.png) |

| Touchpad | Wi-Fi home | Scan sub-page | Password |
|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/pad.png) | ![](docs/screenshots/wifi_main.png) | ![](docs/screenshots/wifi_scan.png) | ![](docs/screenshots/wifi_pass.png) |

> All images are host-rendered previews produced from the same `ui.c` with a fake LCD back-end.

## 🧭 How it works

```
 Human ── round screen (KBD / PAD / WIFI) ─┐
   AI  ── Wi-Fi HTTP :80 /cmd ─────────────┼─▶ commands / hid_actions (mutex, single key state)
   PC  ── USB serial JSON lines ───────────┘                        │
                                                                    ▼
                                                   BLE HID (keyboard + mouse + consumer)
                                                                    │
                                                                    ▼
                                                   🎯 target device (phone / tablet / PC)
 Wi-Fi setup pages ─▶ wifi_mgr (scan / connect / NVS memory / auto-reconnect) ─▶ esp_http_server :80
```

- All three input paths share one key-state machine, so serial, HTTP and the touchscreen never fight over state
- BLE pairing uses Just Works + LE Secure Connections + Bonding with bonds stored in NVS; HID characteristics require an encrypted link
- HTTP `/status` and `/cmd` require the one-time code (`X-API-Token` header or `?token=`); every other GET (including `/`) serves the public API reference

## 🔌 Hardware

- Board: Sunton / CYD **ESP32-2424S012C** (ESP32-C3, 4 MB flash, 1.28" 240×240 round GC9A01 LCD, CST816S capacitive touch)
- Other ESP32-C3 boards with the same round display: verify the pinout yourself

| Signal | GPIO |
|---|---|
| LCD SCLK / MOSI / CS / DC / BL | 6 / 7 / 10 / 2 / 3 |
| Touch I2C SDA / SCL (address 0x15) | 4 / 5 |
| Touch INT / RST | 0 / 1 (current firmware only uses I2C and does not rely on INT) |

## 🚀 Build & flash

Requires ESP-IDF **v5.5** (NimBLE, esp_hid, esp_http_server, esp_wifi and lwIP all ship with ESP-IDF — no managed components to download).

```bash
idf.py set-target esp32c3
idf.py -p /dev/cu.usbmodem* flash monitor
```

- All configuration lives in `sdkconfig.defaults`; if you change it, delete `sdkconfig` before rebuilding
- Partition table is `Single factory app (large)` (1.5 MB); the rest of the 4 MB flash is unused

## 📖 Usage

### First run

1. After flashing, the board advertises as `ESP32 KB Mouse`. Pair it from the target device's Bluetooth settings (no pairing code)
2. On the `WIFI` page tap `SCAN` → pick an SSID → type the password on the on-screen keyboard → `OK`. The network is remembered and reconnected on boot (last network only)
3. The home page shows the IP and a 6-digit `ACCESS CODE`. The code lives in RAM only and is regenerated on every boot and every Wi-Fi reconnection; old codes stop working immediately

### On-device controls

- **Mode switch**: three curved arc tabs along the top rim (keyboard / touchpad / Wi-Fi icons)
- **Keyboard**: on the letter page `123` opens the numeric keypad, `#+=` / `?@#` flip symbol pages, `ABC` returns to letters; `⇧` is one-shot shift; `Ctrl/Alt/Win` are sticky modifiers; `MORE` opens `EXTRA KEYS` (multimedia, Android navigation, system combos) with a bottom-arc `BACK` to return
- **Touchpad**: slide to move (3x→6x acceleration, no start dead zone); tap = left click; **tap, then touch again within 400 ms and slide = drag**; double tap = two clicks; bottom buttons `R` `▼` `▲`
- **Wi-Fi**: home (big single-line IP + code + `SCAN`) → scan sub-page (`PREV`/`RESCAN`/`NEXT` + bottom-arc `BACK`) → password page (plain-text field + shared keyboard, `<` back to scan, `OK` to connect)
- When BLE is not connected the key preview still appears but nothing is sent; if Wi-Fi drops the home page shows `RECONNECTING` while the board retries in the background with backoff

## 🌐 HTTP API (port 80)

| Method | Path | Description |
|---|---|---|
| GET | `/` (or any other GET path) | API reference for AI (`text/markdown`, ~4 KB, **no token**, contains no secrets) |
| GET | `/status` | Device status JSON (token required) |
| POST | `/cmd` | Body is one JSON command object; returns one line of JSON (token required) |

- Auth: `X-API-Token: <6-digit code>` or `?token=<code>`; missing/wrong → `401`
- Request body limit: 1024 bytes; long commands (e.g. `text`) block other HTTP requests while running, local touch UI stays responsive

```bash
IP=192.168.1.50; CODE=482913
curl -s -H "X-API-Token: $CODE" http://$IP/status
curl -s -H "X-API-Token: $CODE" -H "Content-Type: application/json" \
     -d '{"cmd":"text","text":"hello"}' http://$IP/cmd
curl -s -H "X-API-Token: $CODE" -d '{"cmd":"key","key":"c","mods":["ctrl"]}' http://$IP/cmd
curl -s -H "X-API-Token: $CODE" -d '{"cmd":"mouse","action":"click","button":"left"}' http://$IP/cmd
```

### Command protocol (shared by HTTP `/cmd` and USB serial)

On USB serial (USB-Serial/JTAG, no baud rate needed, no auth) each line is one JSON object ending with `\n`; each request gets one JSON response line. Responses always contain `"ok"`; an `"id"` in the request is echoed back.

| `cmd` | Parameters | Description |
|---|---|---|
| `status` / `ping` | — | Returns `name, version, connected(BLE), advertising, wifi_connected, ssid, ip, code, heap` |
| `text` | `text` (ASCII), `delay_ms` (0–1000, default 8) | Types character by character; printable ASCII plus `\n \t \b ESC`; if any character is unsupported the whole request is rejected without typing anything; requires no keys currently held |
| `key` | `key` (single char or name: `enter esc backspace tab space capslock f1..f24 printscreen scrolllock pause insert home pageup delete end pagedown left right up down numlock kp0..kp9 kpenter kp. kp+ kp- kp* kp/ menu`) or `code` (HID usage 0–255); `mods` (`ctrl shift alt/option gui/win/cmd/super/meta` plus `rctrl/rshift/ralt/rgui` … as string or array); `action`: `tap` (default) / `down` / `up`; `hold_ms` (default 12) | `mods` only = press modifiers alone; `down`/`up` hold combos (max 6 keys); modifiers must go in `mods` |
| `mouse` | `action`: `move` (`dx`,`dy`, ±10000, chunked ≤127 per report); `click` (`button` default left, or `right/middle/back/forward`, `count` 1–20, `hold_ms` default 30); `down`/`up` (`button`); `scroll` (`dy`, positive = up) | Relative movement; the host's pointer acceleration applies; no horizontal wheel |
| `release` | — | Releases all keys / modifiers / mouse buttons |
| `disconnect` | — | Drops the current BLE host and advertises again |
| `clear_bonds` | — | Deletes all BLE bonds and advertises again (for broken pairings) |

Error example: `{"id":3,"ok":false,"err":"not connected"}`; others: `invalid JSON`, `unknown cmd`, `unknown key name`, `unknown modifier in "mods"`, `too many keys held (max 6)`, `keys are held; send "release" first`, `non-ASCII text at byte N (US layout only)`, etc.

## 🖥️ PC client `pc/hidctl.py`

Python standard library only (termios on macOS/Linux; on Windows `pip install pyserial`). Uses USB serial by default (auto-detects `/dev/cu.usbmodem*`); `--url` (or `HIDCTL_URL`) switches to HTTP, `--token` (or `HIDCTL_TOKEN`) passes the one-time code.

```bash
python3 pc/hidctl.py status
python3 pc/hidctl.py text "hello world"
python3 pc/hidctl.py key ctrl+c
python3 pc/hidctl.py key --action down ctrl
python3 pc/hidctl.py click left -n 2
python3 pc/hidctl.py move 200 -50
python3 pc/hidctl.py scroll 3
python3 pc/hidctl.py release
python3 pc/hidctl.py clear-bonds

# Over Wi-Fi HTTP
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 status
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 text "hello"
```

Every subcommand supports `--json`, `-v` (firmware logs to stderr), `-p PORT`, `-u URL`, `-t TOKEN`. Combos: `ctrl+c`, `alt+f4`, `gui+r`, `ctrl+shift+t` (`gui` = Command on macOS / Win key on Windows).

## 📊 Resource footprint (compact config, BLE + Wi-Fi + HTTP + UI all active)

| Metric | Value |
|---|---|
| Application image | ~1.06 MiB (~28% of the 1.5 MB app partition free) |
| Flash code / data | ~829 KB / ~171 KB |
| Static DRAM | ~142 KB (44%, including ~95 KB IRAM code) |
| Heap at boot | ~240 KiB |
| Free heap at full load | ~93 KB |

Achieved with `-Os` + newlib nano formatting, WPA-Enterprise/SoftAP disabled, Wi-Fi/PHY code moved out of IRAM (~29 KB static RAM saved), smaller Wi-Fi/NimBLE buffers and a smaller httpd stack. The UI uses no LVGL — just one 11.5 KB 240×24 strip buffer.

## 📁 Project layout

```
main/
  main.c            app_main, USB serial I/O (non-blocking logs), UI task glue
  commands.c/.h     JSON command parser/executor (shared by serial and HTTP)
  ble_hid.c/.h      NimBLE HID device (keyboard + mouse + consumer), advertising, security, conn params
  hid_actions.c/.h  key/mouse state machine, actions, mutex, touchpad motion stream
  keymap.c/.h       ASCII / key-name / modifier mapping (US layout)
  wifi_mgr.c/.h     Wi-Fi STA, scan, connection state machine, NVS credentials, auto-reconnect
  http_api.c/.h     esp_http_server :80 — GET docs, /status, /cmd, X-API-Token
  auth.c/.h         6-digit one-time access code (RAM only)
  ui.c/.h           three-mode touch UI + sub-pages (platform independent, host-previewable)
  gfx.c/.h          hand-drawn shapes/text/arc sectors (strip buffer, 8x8 bitmap font 1–3x)
  font8x8.h         public-domain 8x8 bitmap font (font8x8_basic)
  icons.h           16x16 icons
  lcd.h, lcd_esp.c  LCD abstraction
  gc9a01.c/.h       GC9A01 round LCD SPI driver
  cst816s.c/.h      CST816S touch I2C driver
pc/
  hidctl.py         command-line client (serial / HTTP)
docs/screenshots/   host-rendered UI previews
```

## 🛠️ Implementation notes / pitfalls we hit

- **HID report map**: one composite descriptor — keyboard ID 1 (8 bytes + 1-byte LED output), mouse ID 2 (4 bytes), Consumer Control ID 3 (2-byte 16-bit usage, 0 = release). NimBLE report slots `CONFIG_BT_NIMBLE_SVC_HID_MAX_RPTS=5`; `esp_hidd_dev_init` puts a ~700 B struct on the caller's stack, so the main task stack must be 6144
- **Security**: Just Works + LE Secure Connections + Bonding; `CONFIG_BT_NIMBLE_SM_LVL=2` makes HID GATT characteristics require an encrypted link
- **Advertising**: flags + appearance + TX power + name + UUID 0x1812 fits exactly 30 bytes (name ≤ 17 chars)
- **Connection parameters**: after encryption we request 11.25 ms (some hosts reject) and fall back to 15 ms / latency 0; the host may override with its own policy
- **Touchpad**: CST816S polled every 5 ms (coordinates update ~60–75 Hz); every new coordinate sample is sent as one report (no pacing gate, which caused 1-sample/2-sample merge jitter); single-sample ghost touches never click; drag = tap then touch again and slide within 400 ms
- **Logging pitfall**: NimBLE's default INFO level prints two lines per HID notification; without a serial reader that fills the USB TX buffer and blocks the UI → NimBLE log level set to WARNING and app logs are dropped when the buffer is full (JSON responses still block)
- **Wi-Fi**: STA, `WIFI_PS_NONE`, own NVS credentials (`wifi/ssid`, `wifi/pass`); at `STA_START` the saved credentials are pushed back into the driver (RAM storage) before connecting
- **HTTP**: `httpd` on port 80, exact `/status` and `/cmd` routes first, wildcard `/*` GET serves the docs; `CONFIG_LWIP_MAX_SOCKETS ≥ max_open_sockets(4)+3`
- **UI**: no LVGL; arc sectors are drawn by row-interval scanning (vertical extent computed from the edge angle) instead of per-pixel trig; logic talks to hardware through `ui_services_t` so the same `ui.c` renders preview PNGs on a host with a fake LCD

## 🗺️ Roadmap / ideas

- [ ] Remember multiple Wi-Fi networks (home + phone hotspot, pick whichever is available)
- [ ] On-device macros: store a sequence of key/mouse actions and run them offline
- [ ] Custom combos / more keyboard layouts
- [ ] WebSocket event stream (connection state, key echo)
- [ ] Smaller PCB / battery-powered version

Issues and PRs welcome!

## ⚠️ Known limitations

- On-screen keyboard and `text` support **US-layout ASCII only** (no CJK or other non-ASCII input)
- 6-key rollover keyboard; relative mouse; a long `text` command blocks other HTTP requests
- One BLE host at a time; Wi-Fi remembers only the most recent network; scanning while connected may cause one brief reconnect
- HTTP is plaintext with a 6-digit code — **trusted LAN only, never expose it to the internet**; the serial channel is unauthenticated (physical access = trusted)
- Don't pair the board as your controlling computer's own Bluetooth keyboard, or HTTP-driven keystrokes will land on the controller itself
- The target device must support Bluetooth keyboards/mice (HID over GATT); devices without Bluetooth (e.g. BIOS/UEFI) are not supported

## 📄 License

[Apache-2.0](LICENSE). Third-party components and fonts: see [NOTICE](NOTICE).
