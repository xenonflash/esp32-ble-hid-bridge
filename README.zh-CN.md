<div align="center">

**简体中文** | [English](README.md)

# ESP32 BLE HID Bridge

### 让你的 AI 拥有一双能操作任何蓝牙设备的手 🤖🖐️

一块 ESP32-C3 圆屏小板 = **AI 可编程的蓝牙键盘 + 鼠标**。
AI 发一条 HTTP 命令，它就在目标设备上打字、点击、滑动 —— 像一只坐在设备旁边的物理键鼠。

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-ESP32--C3-red.svg)]()
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5-green.svg)]()
[![API](https://img.shields.io/badge/API-HTTP%20%2B%20USB%20Serial-orange.svg)]()
[![AI Ready](https://img.shields.io/badge/AI-curl%20%2F%20self--documenting-purple.svg)]()

<img src="docs/screenshots/kbd.png" width="220" alt="keyboard"> <img src="docs/screenshots/wifi_main.png" width="220" alt="wifi"> <img src="docs/screenshots/kbd_extra.png" width="220" alt="extra keys">

</div>

---

## 💡 为什么做这个

AI Agent 很会写代码，却很难碰你手边的设备：手机、平板、另一台电脑、电视盒子……
装 ADB？要开调试模式；装远控 App？每台设备装一遍；模拟器？碰不到真实设备。

这块板子绕过了所有软件集成 —— 对目标设备来说，它就是一个普通的蓝牙键盘鼠标：

- 🎯 **目标设备零侵入**：不用 root、不用装 App、不用开调试口；手机 / 平板 / 电脑等支持蓝牙键鼠的设备配对一次即可
- 🧠 **AI 可自学**：`curl http://<设备IP>/` 直接返回完整接口文档（Markdown），AI 读完就会用
- 🕹️ **人也能直接玩**：圆屏自带屏幕键盘 / 触摸板 / Wi-Fi 配网，不插电脑、没有网络也能当键鼠
- 📡 **双控制通道**：局域网 HTTP API（80 端口）+ USB 串口 JSON 协议；Wi-Fi 断了插上 USB 照样能控
- 🪶 **极致轻量**：不用 LVGL 全自绘 UI；完整固件 1.06 MiB，BLE+Wi-Fi+HTTP+UI 全开还剩 ~93 KB 堆
- 🔐 **一次性访问码**：6 位数字每次开机 / 每次连网重新生成，接口默认对局域网不可用

## 🤖 30 秒让 AI 用起来

1. 给板子烧录固件；目标设备蓝牙里配对 `ESP32 KB Mouse`
2. 板子 `WIFI` 页点 `SCAN` 连上你的 Wi-Fi（屏幕键盘输密码），记下主页的 IP 和 6 位 `ACCESS CODE`
3. 把这两样丢给 AI：

> 这台设备在 `http://192.168.1.50`，访问码 `482913`（请求头 `X-API-Token`）。
> 先 `curl` 读它的接口文档，然后在目标设备上帮我……（输入文字 / 点开设置 / 滑到列表底部 / 双击图标）

```bash
# AI 通常先做这两步：自学文档 + 确认已经连上目标设备
curl -s http://192.168.1.50/
curl -s -H "X-API-Token: 482913" http://192.168.1.50/status

# 然后就能发命令了
curl -s -H "X-API-Token: 482913" -d '{"cmd":"text","text":"hello from AI"}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"key","key":"c","mods":["ctrl"]}' http://192.168.1.50/cmd
curl -s -H "X-API-Token: 482913" -d '{"cmd":"mouse","action":"click","button":"left"}' http://192.168.1.50/cmd
```

不想让 AI 拼 curl，用自带 CLI（纯 Python 标准库，零依赖）：

```bash
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 text "hello"
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 click left
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 key ctrl+c
```

> 板子插在控制电脑上时还能走 USB 串口（同一套协议，无需 token）：`python3 pc/hidctl.py status`、`text "hi"`、`key ctrl+c`、`click`、`move 200 -50` …

## ✨ 功能亮点

- **复合 BLE HID**：键盘（6KRO）+ 鼠标（5 键 + 滚轮）+ Consumer 多媒体键，一个设备全搞定
- **圆屏三模式**
  - `KBD`：QWERTY 屏幕键盘 + 3×3 九宫格数字/符号页（覆盖全部 ASCII 符号）+ `EXTRA KEYS` 子页（音量/播放/上下曲、安卓 Back/Home/Menu/搜索、键盘 Home、`Ctrl+Alt+Del`、`Win+L`、`Alt+Tab`）
  - `PAD`：触摸板，带速度加速，轻点 = 单击、轻点后再按住滑动 = 拖拽、`R`/`▲`/`▼` = 右键/滚轮
  - `WIFI`：主页单行大字 IP + 一次性码、扫描子页、明文密码页；自动记住最近 Wi-Fi 并开机 / 掉线自动重连
- **按键预览条**：每个按键按下时屏幕顶部弹出大号字符，手指挡住按键也知道按的是什么
- **贴合圆屏的 UI**：三段圆弧模式按钮、底部圆弧空格 / 返回键，全部自绘、无 LVGL、无堆分配
- **为 AI 设计的接口**：`GET /` 公开文档端点、统一的 JSON 命令协议（串口 / HTTP 一致）、机器可读的 `--json` 输出

## 📸 界面一览

| 键盘 | 按键预览 | 数字九宫格 | 扩展键 |
|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/kbd.png) | ![](docs/screenshots/kbd_pressed.png) | ![](docs/screenshots/kbd_digits.png) | ![](docs/screenshots/kbd_extra.png) |

| 触摸板 | Wi-Fi 主页 | 扫描子页 | 密码页 |
|:---:|:---:|:---:|:---:|
| ![](docs/screenshots/pad.png) | ![](docs/screenshots/wifi_main.png) | ![](docs/screenshots/wifi_scan.png) | ![](docs/screenshots/wifi_pass.png) |

> 以上为主机端用同一份 `ui.c` 渲染的预览图。

## 🧭 它是怎么工作的

```
 人 ── 圆屏 (KBD / PAD / WIFI) ─┐
 AI ── Wi-Fi HTTP :80 /cmd ─────┼─▶ commands / hid_actions（互斥锁，统一维护按键状态）
 PC ── USB 串口 JSON 行 ─────────┘                        │
                                                          ▼
                                              BLE HID（键盘 + 鼠标 + Consumer）
                                                          │
                                                          ▼
                                              🎯 目标设备（手机 / 平板 / 电脑）
 Wi-Fi 配网页 ─▶ wifi_mgr（扫描 / 连接 / NVS 记忆 / 自动重连）─▶ esp_http_server :80
```

- 三路输入共用同一套按键状态机，串口 / HTTP / 触摸屏互不抢状态
- BLE 配对用 Just Works + LE Secure Connections + Bonding，绑定存 NVS；HID 特征要求加密链路才可访问
- HTTP `/status`、`/cmd` 需要一次性码（`X-API-Token` 头或 `?token=`），任意其他 GET（含 `/`）返回公开接口文档

## 🔌 硬件

- 板子：Sunton / CYD **ESP32-2424S012C**（ESP32-C3，4MB Flash，1.28" 240×240 圆屏 GC9A01，CST816S 电容触摸）
- 其他 ESP32-C3 + 同款圆屏的板子请自行核对引脚

| 信号 | GPIO |
|---|---|
| LCD SCLK / MOSI / CS / DC / BL | 6 / 7 / 10 / 2 / 3 |
| 触摸 I2C SDA / SCL（地址 0x15） | 4 / 5 |
| 触摸 INT / RST | 0 / 1（当前固件只用 I2C，不依赖 INT） |

## 🚀 构建与烧录

需要 ESP-IDF **v5.5**（NimBLE、esp_hid、esp_http_server、esp_wifi、lwIP 全部来自 IDF 自带，无需下载托管组件）。

```bash
idf.py set-target esp32c3
idf.py -p /dev/cu.usbmodem* flash monitor
```

- 配置都在 `sdkconfig.defaults`；改过它需要删掉 `sdkconfig` 再构建才生效
- 分区表 `Single factory app (large)`（1.5MB），4MB Flash 其余未用

## 📖 使用说明

### 首次使用

1. 烧录后板子以 `ESP32 KB Mouse` 广播 BLE，在目标设备蓝牙设置里搜索并配对（无需配对码）
2. `WIFI` 页点 `SCAN` → 选 SSID → 屏幕键盘输密码 → `OK`；之后开机自动重连并记住该网络（只记最近 1 个）
3. 主页显示 IP 和 6 位 `ACCESS CODE`：码只存 RAM，每次开机 / 每次 Wi-Fi 重连都重新生成，旧码立即失效

### 屏幕操作

- **模式切换**：顶部三段圆弧按钮（键盘 / 触摸板 / Wi-Fi 图标）
- **键盘**：字母页 `123` 进九宫格数字页，`#+=` / `?@#` 翻符号页，`ABC` 回字母页；`⇧` 单次大写；`Ctrl/Alt/Win` 粘滞修饰；`MORE` 进 `EXTRA KEYS`（多媒体、安卓导航、组合键），子页底部圆弧 `BACK` 返回
- **触摸板**：滑动移动（3x→6x 加速，无起步死区）；轻点单击；**轻点后 400ms 内再按住滑动 = 拖拽**；双击 = 两次单击；底部 `R` `▼` `▲`
- **Wi-Fi**：主页（大字 IP + CODE + `SCAN`）→ 扫描子页（`PREV`/`RESCAN`/`NEXT` + 底部圆弧 `BACK`）→ 密码页（明文输入框 + 复用键盘，`<` 返回扫描页，`OK` 连接）
- 未连接 BLE 时按键仍显示预览条但不发送；Wi-Fi 掉线时主页显示 `RECONNECTING` 并后台退避重连

## 🌐 HTTP API（端口 80）

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/`（或任意其他 GET 路径） | 给 AI 看的接口文档（`text/markdown`，约 4KB，**无需 token**，不含密钥） |
| GET | `/status` | 设备状态 JSON（需 token） |
| POST | `/cmd` | 请求体为一个 JSON 命令对象，返回一行 JSON 结果（需 token） |

- 鉴权：`X-API-Token: <6位CODE>` 或 `?token=<CODE>`；缺失 / 错误返回 `401`
- 请求体最大 1024 字节；长命令（如 `text`）执行期间其它 HTTP 请求排队，本地屏幕操作不受影响

```bash
IP=192.168.1.50; CODE=482913
curl -s -H "X-API-Token: $CODE" http://$IP/status
curl -s -H "X-API-Token: $CODE" -H "Content-Type: application/json" \
     -d '{"cmd":"text","text":"hello"}' http://$IP/cmd
curl -s -H "X-API-Token: $CODE" -d '{"cmd":"key","key":"c","mods":["ctrl"]}' http://$IP/cmd
curl -s -H "X-API-Token: $CODE" -d '{"cmd":"mouse","action":"click","button":"left"}' http://$IP/cmd
```

### 命令协议（HTTP `/cmd` 与 USB 串口通用）

USB 串口（USB-Serial/JTAG，无需波特率、无鉴权）上是一行一个 JSON 对象、`\n` 结尾；每个请求得到一行 JSON 响应。响应必含 `"ok"`，请求带 `"id"` 会原样回显。

| `cmd` | 参数 | 说明 |
|---|---|---|
| `status` / `ping` | — | 返回 `name, version, connected(BLE), advertising, wifi_connected, ssid, ip, code, heap` |
| `text` | `text`（ASCII），`delay_ms`（0–1000，默认 8） | 逐字符敲击；支持可打印 ASCII 与 `\n \t \b ESC`；含不支持字符时整条拒绝、不输入任何字符；要求当前没有按住的键 |
| `key` | `key`（单字符或名称：`enter esc backspace tab space capslock f1..f24 printscreen scrolllock pause insert home pageup delete end pagedown left right up down numlock kp0..kp9 kpenter kp. kp+ kp- kp* kp/ menu`）或 `code`（HID usage 0–255）；`mods`（`ctrl shift alt/option gui/win/cmd/super/meta` 及 `rctrl/rshift/ralt/rgui` 等，字符串或数组）；`action`：`tap`(默认)/`down`/`up`；`hold_ms`（默认 12） | 仅 `mods` 表示只按修饰键；`down/up` 可按住多键（最多 6 键）；修饰键必须放进 `mods` |
| `mouse` | `action`：`move`（`dx`,`dy`，±10000，自动分块 ≤127/次）；`click`（`button` 默认 left，另 `right/middle/back/forward`，`count` 1–20，`hold_ms` 默认 30）；`down`/`up`（`button`）；`scroll`（`dy`，正=上滚） | 相对移动，受目标系统鼠标加速影响；不支持横向滚轮 |
| `release` | — | 释放所有按键 / 修饰键 / 鼠标键 |
| `disconnect` | — | 断开当前 BLE 主机连接并重新广播 |
| `clear_bonds` | — | 清除全部 BLE 绑定并重新广播（配对异常时用） |

错误示例：`{"id":3,"ok":false,"err":"not connected"}`；其它：`invalid JSON`、`unknown cmd`、`unknown key name`、`unknown modifier in "mods"`、`too many keys held (max 6)`、`keys are held; send "release" first`、`non-ASCII text at byte N (US layout only)` 等。

## 🖥️ PC 客户端 `pc/hidctl.py`

纯 Python 标准库（macOS / Linux 用 termios；Windows 需 `pip install pyserial`）。默认走 USB 串口自动找 `/dev/cu.usbmodem*`；`--url`（或 `HIDCTL_URL`）走 HTTP，`--token`（或 `HIDCTL_TOKEN`）传一次性码。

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

# 走 Wi-Fi HTTP
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 status
python3 pc/hidctl.py --url http://192.168.1.50 --token 482913 text "hello"
```

所有子命令支持 `--json`（原始响应）、`-v`（固件日志到 stderr）、`-p PORT`、`-u URL`、`-t TOKEN`。组合键：`ctrl+c`、`alt+f4`、`gui+r`、`ctrl+shift+t`（`gui` = macOS Command / Win 键）。

## 📊 资源占用（精简版配置，BLE + Wi-Fi + HTTP + UI 全开）

| 指标 | 数值 |
|---|---|
| 应用固件 | ~1.06 MiB（1.5MB app 分区余 ~28%） |
| Flash 代码 / 数据 | ~829 KB / ~171 KB |
| 静态 DRAM 占用 | ~142 KB（44%，含 IRAM 代码 ~95 KB） |
| 启动可用堆 | ~240 KiB |
| 满载剩余堆 | ~93 KB |

手段：`-Os` + newlib nano、关闭 WPA-Enterprise / SoftAP、Wi-Fi/PHY 代码移出 IRAM（省 ~29KB 静态 RAM）、缩小 Wi-Fi / NimBLE 缓冲与 httpd 栈。UI 不使用 LVGL，只有一个 240×24 的 11.5KB 条带缓冲。

## 📁 文件结构

```
main/
  main.c            app_main、USB 串口读写（日志非阻塞输出）、UI 任务胶水
  commands.c/.h     JSON 命令解析与执行（串口 / HTTP 共用）
  ble_hid.c/.h      NimBLE HID 设备（键盘+鼠标+Consumer）、广播、安全参数、连接间隔协商
  hid_actions.c/.h  按键/鼠标状态机、动作、互斥锁、触摸板位移流
  keymap.c/.h       ASCII/键名/修饰键映射（US 布局）
  wifi_mgr.c/.h     Wi-Fi STA、扫描、连接状态机、NVS 凭据、自动重连
  http_api.c/.h     esp_http_server :80，GET 文档、/status、/cmd、X-API-Token
  auth.c/.h         6 位数字一次性访问码（仅 RAM）
  ui.c/.h           三模式触摸 UI + 子页面（平台无关，可主机端用假 LCD 渲染预览）
  gfx.c/.h          自绘图形/文字/圆弧扇区（条带缓冲，8x8 点阵字 1–3 倍放大）
  font8x8.h         公共领域 8x8 点阵字库（font8x8_basic）
  icons.h           16x16 图标
  lcd.h, lcd_esp.c  LCD 抽象层
  gc9a01.c/.h       GC9A01 圆屏 SPI 驱动
  cst816s.c/.h      CST816S 触摸 I2C 驱动
pc/
  hidctl.py         命令行客户端（串口 / HTTP）
docs/screenshots/   主机端渲染的 UI 预览图
```

## 🛠️ 实现要点 / 踩过的坑

- **HID 描述符**：单份复合 Report Map —— 键盘 ID 1（8 字节 + 1 字节 LED 输出）、鼠标 ID 2（4 字节）、Consumer Control ID 3（2 字节 16 位 usage，0=释放）。NimBLE 报告槽位 `CONFIG_BT_NIMBLE_SVC_HID_MAX_RPTS=5`；`esp_hidd_dev_init` 在调用者栈上放约 700B 结构体，主任务栈需 6144
- **安全**：Just Works + LE Secure Connections + Bonding；`CONFIG_BT_NIMBLE_SM_LVL=2` 让 HID GATT 特征要求加密链路
- **广播**：Flags + Appearance + TX Power + Name + UUID 0x1812 刚好 30 字节（名称 ≤17 字符）
- **BLE 连接参数**：加密后请求 11.25ms（可能被拒）→ 退 15ms / latency=0；主机按自身策略覆盖时以主机为准
- **触摸板**：5ms 轮询 CST816S（坐标约 60–75Hz），每个新坐标立刻发一包，不做节拍合并；单采样幽灵触摸不触发点击；拖拽 = 轻点后 400ms 内再按住滑动
- **日志坑**：NimBLE 默认 INFO 会为每条通知打两行日志，没人读串口时会写满 USB TX 缓冲阻塞 UI → NimBLE 日志降到 WARNING，应用日志缓冲满即丢弃（JSON 响应仍阻塞发送）
- **Wi-Fi**：STA、`WIFI_PS_NONE`、自管 NVS 凭据（`wifi/ssid`、`wifi/pass`），`STA_START` 时把凭据写回驱动（RAM 存储）再连接
- **HTTP**：`httpd` 端口 80，`/status`、`/cmd` 精确路由优先，`/*` 通配 GET 返回文档；`CONFIG_LWIP_MAX_SOCKETS ≥ max_open_sockets(4)+3`
- **UI**：无 LVGL；圆弧扇区按行区间扫描绘制，不逐像素做三角函数；逻辑与硬件通过 `ui_services_t` 回调解耦，方便主机端用假 LCD 出预览图

## 🗺️ 想法 / Roadmap

- [ ] 记忆多个 Wi-Fi 网络（家里 + 手机热点自动挑可用的）
- [ ] 板载宏：把一串键鼠动作存到设备端离线执行
- [ ] 自定义组合键 / 更多布局
- [ ] WebSocket 事件推送（连接状态、按键回显）
- [ ] 更小的 PCB / 电池供电版本

欢迎 Issue / PR！

## ⚠️ 已知限制

- 屏幕键盘和 `text` 只支持 **US 键盘布局的 ASCII**；非 ASCII（中文等）无法输入
- 键盘 6 键无冲；鼠标为相对坐标；`text` 长命令会阻塞其它 HTTP 请求
- 同一时间只连一个 BLE 主机；Wi-Fi 只记最近 1 个网络；已连接时扫描可能触发一次短暂重连
- HTTP 明文 + 6 位数字码，**仅适合可信局域网，切勿做端口映射暴露公网**；串口通道不鉴权（物理接触即可信）
- 控制端电脑不要把板子配成自己的蓝牙键盘，否则 HTTP 发来的键鼠会打进控制端自己
- 目标设备需要支持蓝牙键鼠（HID over GATT）；不支持蓝牙的电脑 / BIOS 不适用

## 📄 License

[Apache-2.0](LICENSE)。第三方组件与字体见 [NOTICE](NOTICE)。
