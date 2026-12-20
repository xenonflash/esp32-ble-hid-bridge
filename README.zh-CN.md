<div align="center">

[English](README.md) | **简体中文**

# ESP32 BLE HID Bridge

### 让你的 AI 拥有一双能操作任何蓝牙设备的手 🤖🖐️

一块 ESP32-C3 圆屏小板 = **AI 可编程的蓝牙键盘 + 鼠标**。
AI 发一条 HTTP 命令，它就在目标设备上打字、点击、滑动 —— 像一只坐在设备旁边的物理键鼠。

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-ESP32--C3-red.svg)]()
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5-green.svg)]()
[![API](https://img.shields.io/badge/API-HTTP%20%2B%20USB%20Serial-orange.svg)]()

<img src="docs/screenshots/kbd.png" width="220" alt="keyboard"> <img src="docs/screenshots/wifi_main.png" width="220" alt="wifi"> <img src="docs/screenshots/kbd_extra.png" width="220" alt="extra keys">

</div>

---

- 🎯 **目标设备零侵入** —— 不用装 App、不用 root、不开调试口，蓝牙配对 `ESP32 KB Mouse` 即可
- 🧠 **AI 可自学** —— `curl http://<设备IP>/` 直接返回完整接口文档，AI 读完就能开始操作
- 🕹️ **人也能用** —— 圆屏自带键盘、触摸板（轻点/拖拽/滚轮）和 Wi-Fi 配网，没有网络也能当键鼠
- 📡 **双控制通道** —— Wi-Fi HTTP API（80 端口）或 USB 串口，同一套 JSON 协议
- 🪶 **轻量** —— 无 LVGL，固件 1.06 MiB，全功能满载还剩 ~93 KB 堆
- 🔐 **一次性访问码** —— 6 位数字，每次开机 / 每次连 Wi-Fi 重新生成

## 🤖 30 秒上手

1. 烧录固件，目标设备蓝牙配对 `ESP32 KB Mouse`，在板子 `WIFI` 页连上 Wi-Fi
2. 把主页显示的 IP 和 6 位 `ACCESS CODE` 丢给 AI：

> 这台设备在 `http://192.168.1.50`，访问码 `482913`（请求头 `X-API-Token`）。
> 先 `curl` 读它的接口文档，然后在目标设备上……（输入文字 / 点一点 / 滑一滑）

```bash
curl -s http://192.168.1.50/                                   # 接口文档（公开）
curl -s -H "X-API-Token: 482913" http://192.168.1.50/status    # 是否已连上目标设备
curl -s -H "X-API-Token: 482913" -d '{"cmd":"text","text":"hello"}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"mouse","action":"click"}' http://192.168.1.50/cmd
```

或者用自带 CLI（纯 Python 标准库；默认 USB 串口，`--url` 走 HTTP）：

```bash
python3 pc/hidctl.py status
python3 pc/hidctl.py text "hello world"
python3 pc/hidctl.py key ctrl+c
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 click left
```

## 📸 更多界面

| 按键预览 | 数字九宫格 | 触摸板 | 扫描 | 密码页 |
|:---:|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/kbd_pressed.png) | ![](docs/screenshots/kbd_digits.png) | ![](docs/screenshots/pad.png) | ![](docs/screenshots/wifi_scan.png) | ![](docs/screenshots/wifi_pass.png) |

## 🚀 构建

需要 ESP-IDF **v5.5**。板子：Sunton / CYD **ESP32-2424S012C**（ESP32-C3，4MB Flash，1.28" 240×240 圆屏 GC9A01，CST816S 触摸）。

```bash
idf.py set-target esp32c3
idf.py -p /dev/cu.usbmodem* flash monitor
```

配置都在 `sdkconfig.defaults`。全部命令、字段和错误信息由设备在 `GET /` 直接提供（也写在 `main/http_api.c` 里）；USB 串口是同一套 JSON 命令但不鉴权。

## ⚠️ 注意

- 屏幕键盘和 `text` 只支持 **US 布局 ASCII**
- HTTP + 6 位码只适合**可信局域网**，不要暴露到公网
- 控制端电脑不要把板子配对成自己的蓝牙键盘
- 目标设备需要支持蓝牙键鼠

## 📄 License

[Apache-2.0](LICENSE)。第三方组件与字体见 [NOTICE](NOTICE)。
