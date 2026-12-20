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

<img src="docs/screenshots/kbd.png" width="220" alt="keyboard"> <img src="docs/screenshots/wifi_main.png" width="220" alt="wifi"> <img src="docs/screenshots/kbd_extra.png" width="220" alt="extra keys">

</div>

---

- 🎯 **Zero intrusion on the target** — no app, no root, no debug port; just pair `ESP32 KB Mouse` over Bluetooth
- 🧠 **Self-documenting for AI** — `curl http://<device-ip>/` returns the full API reference; the AI reads it and starts typing
- 🕹️ **Usable by humans** — on-device round-screen keyboard, touchpad (tap, drag, scroll) and Wi-Fi setup; works without a network
- 📡 **Two control channels** — Wi-Fi HTTP API on port 80, or USB serial with the same JSON protocol
- 🪶 **Small** — no LVGL, 1.06 MiB firmware, ~93 KB free heap with everything running
- 🔐 **One-time code** — 6-digit access code regenerated on every boot / Wi-Fi connection

## 🤖 30 seconds

1. Flash, pair `ESP32 KB Mouse` on the target device, connect Wi-Fi on the board's `WIFI` page
2. Tell your AI the IP and the 6-digit `ACCESS CODE` shown on the home screen:

> The device is at `http://192.168.1.50`, access code `482913` (`X-API-Token` header).
> First `curl` its API docs, then on the target device… (type text / click around / scroll)

```bash
curl -s http://192.168.1.50/                                   # docs (public)
curl -s -H "X-API-Token: 482913" http://192.168.1.50/status    # connected? ip? code?
curl -s -H "X-API-Token: 482913" -d '{"cmd":"text","text":"hello"}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"mouse","action":"click"}' http://192.168.1.50/cmd
```

Or use the bundled CLI (Python standard library only; USB serial by default, `--url` for HTTP):

```bash
python3 pc/hidctl.py status
python3 pc/hidctl.py text "hello world"
python3 pc/hidctl.py key ctrl+c
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 click left
```

## 📸 More screens

| Key preview | Numeric keypad | Touchpad | Scan | Password |
|:---:|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/kbd_pressed.png) | ![](docs/screenshots/kbd_digits.png) | ![](docs/screenshots/pad.png) | ![](docs/screenshots/wifi_scan.png) | ![](docs/screenshots/wifi_pass.png) |

## 🚀 Build

Requires ESP-IDF **v5.5**. Board: Sunton / CYD **ESP32-2424S012C** (ESP32-C3, 4 MB flash, 1.28" 240×240 round GC9A01 LCD, CST816S touch).

```bash
idf.py set-target esp32c3
idf.py -p /dev/cu.usbmodem* flash monitor
```

All config lives in `sdkconfig.defaults`. The full command set, fields and error messages are served by the device at `GET /` (and documented in `main/http_api.c`); the serial channel speaks the same JSON commands without auth.

## ⚠️ Caveats

- On-screen keyboard and `text` support **US-layout ASCII only**
- HTTP + 6-digit code is for a **trusted LAN** — never expose it to the internet
- Don't pair the board as your controlling computer's own Bluetooth keyboard
- The target device must support Bluetooth keyboards/mice

## 📄 License

[Apache-2.0](LICENSE). Third-party components and fonts: see [NOTICE](NOTICE).
