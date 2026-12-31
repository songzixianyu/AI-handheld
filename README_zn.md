# AI-handheld

<p align="center">
  <img src="docs/images/handheld-white.png" alt="白色 D126 AI 掌机，配有双摇杆、十字键和四个操作键" width="720"/>
</p>

**中文** | [English](README.md)

**快速链接**

- [准备 Luban-Lite 开发环境](#13-开发环境)
- [编译与首次烧录](#14-编译与烧录)
- [工程目录与分区](#9-软件架构)
- [Lua 游戏、存档与按键](#11-内置应用)
- [商店与 AI 服务配置](#10-云端服务与-api)

v1.0.0 提供 **Luban-Lite 源码覆盖包**。请先准备指定版本的原厂 SDK，再叠加本仓库文件。开源包不含完整 SDK、工具链、游戏、可烧录镜像、企业服务地址或凭据。

---

## 目录

1. [产品概述](#1-产品概述)
2. [核心特性](#2-核心特性)
3. [应用场景](#3-应用场景)
4. [系统架构](#4-系统架构)
5. [硬件规格](#5-硬件规格)
6. [网络架构](#6-网络架构)
7. [外设与引脚](#7-外设与引脚)
8. [原理图与资料](#8-原理图与资料)
9. [软件架构](#9-软件架构)
10. [云端服务与 API](#10-云端服务与-api)
11. [内置应用](#11-内置应用)
12. [通信协议](#12-通信协议)
13. [开发环境](#13-开发环境)
14. [编译与烧录](#14-编译与烧录)
15. [调试与常见问题](#15-调试与常见问题)

## 1. 产品概述

**AI-handheld** 是基于匠芯创 D126 的开源游戏掌机。3.45 英寸屏幕的分辨率为 640 × 480。玩家可以用双摇杆、十字键和四个肩键操作游戏。系统运行在 RT-Thread 上，游戏和存档保存在 microSD 卡中。

本地游戏无需账号。要使用在线商店、AI 对话或在线升级，开发者需在编译时配置兼容的服务。

## 2. 核心特性

| 使用条件 | 能做什么 |
| --- | --- |
| 无游戏 | 打开菜单、查看按键说明、切换语言、进行硬件自检 |
| SD 卡上已有兼容游戏 | 浏览、搜索、收藏和运行游戏。接入存档的游戏支持自动存档和三个手动槽 |
| 无云服务配置 | 可连接 Wi-Fi、使用手机辅助配网和数据线传输。菜单显示「游戏管理」，隐藏未启用的 AI、设备绑定和在线升级，保留设备信息与 SD 升级 |
| 接入兼容服务后 | 按已配置的模块启用网络校时、商店、设备资料、AI 文本和语音对话、在线升级 |

## 3. 应用场景

- 已装好固件，想放入游戏或恢复进度，先看[卡内目录和按键说明](#11-内置应用)。
- 开发游戏时，在 `MAIN.LUA` 返回的游戏表中实现 `save()` 和 `load(data)`。同一游戏的更新版沿用 `saveId`，不同游戏要用不同的 ID。
- 做装配检查时，打开[硬件自检](#15-调试与常见问题)，一页核对实体按键、摇杆、灯、振动、收音、两个出音通道和附近 Wi-Fi。

## 4. 系统架构

```mermaid
flowchart TD
    Boot["引导程序 · 选择系统槽"] --> Main["RT-Thread · main.c"]
    Main --> Keys["实体按键与摇杆"]
    Keys --> Router["core · 页面与焦点"]
    Router --> Pages["pages · 操作与界面"]
    Router --> Game["game · Lua 运行时"]
    Pages --> Service["services · 存储、网络、诊断"]
    Service --> Card["SD 卡 · Games 与 Saves"]
    Game --> Card
    Pages --> UI["ui · 字体与绘制"]
    Game --> HW["drivers · 显示与音频"]
    UI --> HW
```

从游戏库按 SELECT 进入菜单。B 逐级返回，退出子页后恢复选中行。游戏中短按 START 进入暂停页。USB 传输期间电脑接管 SD 卡，安全弹出并退出传输后，掌机重新挂载和扫描。

## 5. 硬件规格

| 项目 | V1.0 目标板 |
| --- | --- |
| 主控与存储 | D126FCR，配置频率 480 MHz，16 MiB PSRAM，16 MiB SPI NOR |
| 屏幕 | NV3051F，640 × 480，RGB888，双通道 MIPI DSI |
| 输入与反馈 | 18 个低电平有效按键、双模拟摇杆、状态灯、振动马达 |
| 音频 | ES8311、麦克风、耳机检测、两路可分别使能的单声道功放 |
| 无线 | AIC8800DL，Wi-Fi 经 SDIO，蓝牙自检仅读 HCI 版本 |
| 电源与传感 | BQ27220 电量计、CX25601N 充电管理、SC7A20 三轴加速度计 |

## 6. 网络架构

```mermaid
flowchart LR
    Phone["手机浏览器"] -->|本地配网| AP["掌机热点"]
    AP --> Join["加入 Wi-Fi"]
    Menu["掌机网络设置"] --> Join
    Join --> DHCP["DHCP 取得地址"]
    DHCP --> Clock["校时配置"]
    Clock --> Store["商店与封面"]
    Clock --> Control["控制服务"]
    Control --> Voice["AI 会话"]
    Control --> Account["资料与绑定"]
    Control --> OTA["在线升级"]
```

可直接在掌机上选择无线网络，也可以用手机连接掌机热点辅助配网。连上 Wi-Fi 后，各项在线功能仍取决于固件编译时的配置。

## 7. 外设与引脚

| 信号，顺序与右栏一致 | D126 引脚 |
| --- | --- |
| 十字键 上 / 下 / 左 / 右 | PE8 / PE4 / PE5 / PE6 |
| A / B / X / Y | PE3 / PE1 / PE0 / PE2 |
| L1 / R1 / L2 / R2 | PD1 / PD2 / PD3 / PD4 |
| L3 / R3 · 摇杆按压 | PE10 / PE11 |
| 音量 + / − | PD5 / PD6 |
| SELECT / START | PD7 / PA0 |
| 左摇杆 X / Y · 向右、向下读数增大 | PA3 / PA2 |
| 右摇杆 X / Y · 向右、向下读数减小 | PA5 / PA4 |
| UART0 发送 / 接收 | PA0 / PA1 |
| I²C1 时钟 / 数据 | PC4 / PC5 |
| I²S0 数据输入 / 输出 / LRCK / BCLK / MCLK | PD11 / PD12 / PD13 / PD14 / PD15 |
| 喇叭 1 / 2 功放使能 · 高有效 | PD10 / PD24 |
| 耳机检测 | PA7 (GPADC7) |
| 指示灯 / 振动马达 | PD16 / PD25 |
| USB 接电检测 / 充电状态 / 关机请求 | PA8 / PD0 (STAT) / PD27 |
| USB0 D− / D+ | PN0 / PN1 |
| TF 卡 CMD / CLK / D3 / D0 / D1 / D2 | PB6 / PB7 / PB8 / PB9 / PB10 / PB11 |
| 无线 SDIO / 蓝牙 HCI | PE12–PE17 / PB18–PB21 |
| MIPI DSI 数据 0 / 数据 1 / 时钟，均按 −、+ 排列 | PD18–19 / PD20–21 / PD22–23 |
| 屏幕复位 / 背光 | PD9 / PD17 (XPWM4) |

- I²C1 的 7 位地址为 ES8311 `0x18`、加速度计 `0x19`、电量计 `0x55`。音频方向以主控为参照。
- START、BOOT 和 UART0 TX 共用 PA0。正常开机松开 START，按住时串口可能缺字。电源键由独立电源控制器处理，不计入 18 键。
- PA8 判断外部供电，PD0 读取充电状态。接电与正在充电是两个不同读数。状态灯颜色取决于实际灯珠。

## 8. 原理图与资料

查阅[应用配置](d126-hubLua/target/configs/d12p_d126-demo124-nor_rt-thread_md345_defconfig)、[引脚复用](d126-hubLua/target/d12p/d126-demo124-nor/pinmux.c)、[显示驱动](d126-hubLua/bsp/artinchip/drv/display/panel/panel_dsi_nv3051f_640x480.c)和[分区定义](d126-hubLua/target/d12p/d126-demo124-nor/pack/image_cfg.json)。仓库不附整板原理图。移植前请用目标板原理图核对第 7 节的信号与实际器件。

自有代码和构建脚本采用 [GPL-3.0-or-later](LICENSE)。第三方组件、图形和字形保留各自许可。来源、变更及再分发说明见[来源和变更说明](NOTICE.md)。

## 9. 软件架构

```text
d126-hubLua/
├── application/
│   ├── baremetal/bootloader/
│   └── rt-thread/md345/
│       ├── main.c
│       ├── core/
│       ├── ui/
│       ├── pages/
│       ├── services/
│       ├── drivers/
│       ├── config/
│       ├── game/
│       ├── lua/
│       ├── opus/
│       ├── third_party/
│       └── tools/
├── bsp/
├── kernel/
├── packages/
└── target/
```

[掌机应用目录](d126-hubLua/application/rt-thread/md345/) 位于 `d126-hubLua/application/rt-thread/md345`。启动程序选择系统分区，RT-Thread 启动应用，`main.c` 轮询按键并分派给系统菜单或游戏。游戏和系统自检共用显示、按键和音频驱动。

| 要看什么 | 从哪里开始 |
| --- | --- |
| 页面跳转和焦点 | `core/hub.c` 处理页面切换和按键分派。各页的按键行为在 `pages/` 下对应的 `*_input.c` 中 |
| 菜单和语言 | `pages/settings/menu_input.c` 处理操作，`pages/settings/settings_view.inc` 绘制，`core/hub_language.c` 保存选择 |
| 公共绘制和文字 | `ui/md_view.c`、`ui/hub_widgets.inc` 提供绘制工具，`ui/hub_view.inc` 分派各页绘制。标签在 `tools/label_text.py` |
| 硬件和自检 | `drivers/` 适配按键、音频、显示和电源。`pages/diagnostics/` 处理快检交互，`services/diagnostics/` 调用硬件 |
| 游戏加载和存档 | `game/library.c` 扫描目录，`game/md_core.c`、`game/cart.c` 运行游戏，`services/storage/md_saves.c`、`game/cart_save.c` 处理存档 |
| 商店 | `pages/store/` 处理按键与显示。`services/store/` 管目录、缓存、下载及安装，`services/store/store_download.c` 处理下载重试 |
| 账号、AI 和升级 | `services/account/`、`services/ai/`、`services/ota/` 分别处理对应业务。传输和校时见 `services/network/` 和 `services/clock/` |
| 接入自己的服务 | `config/` 放编译配置和证书。见下方「自有服务」 |
| 应用目录之外 | [启动程序](d126-hubLua/application/baremetal/bootloader/)、[板级配置](d126-hubLua/target/configs/)、[引脚分配](d126-hubLua/target/d12p/d126-demo124-nor/pinmux.c)、[无线补丁](wifi.patch) |

**字体** 由 `tools/make_fonts.py` 使用 SDK 的 `NotoSansSC-Regular.ttf` 生成中文、英数、按键标签和基础字库，无需安装 Windows 字体。少量补字可追加到 `tools/font_patch.txt` 后重编。也可在 SD 卡 `Fonts` 中放入可信的 TTF 并重新扫描游戏库。掌机优先打开 `extra.ttf`，只补缺字。变更字体或渲染工具后对比 `game_font.bin` 的 SHA-256，若不同则需完整烧录。

### SPI NOR 分区

| 名称 | 起始偏移 | 容量 | 用途 |
| --- | --- | --- | --- |
| `spl` | `0x000000` | 512 KiB | 引导程序 |
| `env` | `0x080000` | 128 KiB | 引导环境 |
| `env_r` | `0x0A0000` | 128 KiB | 备用环境 |
| `userid` | `0x0C0000` | 256 KiB | 设备数据 |
| `os` | `0x100000` | 4 MiB | 系统槽 A |
| `rodata` | `0x500000` | 6 MiB | 基础字库 |
| `os_r` | `0xB00000` | 4 MiB | 系统槽 B |
| `data` | `0xF00000` | 512 KiB | 本地设置 |

末尾 `0xF80000` 起的 512 KiB 不在当前分区表内。分区表描述空间分配，实际写入内容取决于镜像。升级写入备用系统槽，由启动程序选择试运行槽。启动次数超限且未确认时回退。请勿在写入期间断电。

## 10. 云端服务与 API

服务地址和功能开关只在编译时设置，修改后须重新编译并烧录。固件不从存储卡读取服务地址。

默认开源版的「游戏管理」提供本地搜索、收藏和启动。按 B 先清除搜索、返回全部，再回菜单。空库按 A 进入本机传输。未配置的 AI、设备绑定和在线升级入口隐藏。用户信息、固件版本和存储卡升级仍可使用。

在独立工作目录中，可以将以下开关设为 `0` 关闭相应模块。默认值为 `1`，实际启用还取决于对应配置。保持公开模板原样，私有修改仅用于自己的构建。

| 文件 | 开关 |
| --- | --- |
| [config/api_endpoints.h](d126-hubLua/application/rt-thread/md345/config/api_endpoints.h) | `D126_ENABLE_STORE` 控制在线商店，关闭时显示「游戏管理」 |
| `config/api_endpoints.h` | `D126_ENABLE_AI`、`D126_ENABLE_PROFILE`、`D126_ENABLE_ONLINE_OTA` 分别控制 AI、设备绑定与资料、在线升级。SD 升级独立保留 |

默认的 18 项服务配置均为空。仅在**独立工作目录**的掌机应用目录下新建 `config/cloudzao_local.h`。从[公开模板](d126-hubLua/application/rt-thread/md345/config/cloudzao_endpoints.h)复制 18 行 `#define`，保留字段名和双引号，未使用的值保持空字符串。不要修改受版本控制的公开模板。从旧版迁移时请将原有本地头文件移入 `config/`，按模板补齐全部字段。请在新的 SDK 工作目录中叠加新版源码，避免残留旧路径的源文件。修改后从工作目录根部重新运行 `.\build.cmd`。

| 模块 | 配置和接口约定 |
| --- | --- |
| 网络校时 | `NTP_NUMERIC` 为 IPv4 地址，`NTP_FIRST`、`NTP_SECOND` 为域名。三项都非空才启用网络校时，商店和控制服务也依赖这三项 |
| 商店 | `STORE_HOST` 不含协议头。路径以斜杠开头，`STORE_PATH` 含一个 `%u` 页码，从 0 开始，每批 100 条。`STORE_DOWNLOAD`、`STORE_COVER` 各含一个 `%s` 游戏标识。四项均需配置 |
| 设备初始化、绑定和在线升级 | `CONSOLE_HOST` 和 `CONSOLE_PATH` 指向控制服务。路径保留末尾斜杠，`CONSOLE_ACTIVATE_SUFFIX` 填写激活操作的相对路径，三项均需配置。AI 会话地址由服务端下发 |
| 设备资料 | 还需 `DEVICE_HOST` 和 `DEVICE_PATH`。资料路径不带末尾斜杠和查询参数，另需 `DEVICE_FULL_QUERY`、`DEVICE_INCREMENTAL_QUERY` 两个以问号开头的查询串，以及 `DEVICE_ACK_SUFFIX` 回执路径后缀。五项齐全且已配置控制服务才会启用。头像地址由资料返回 |
| 旧版下载源 | `FIRMWARE_HTTP_HOST`、`FIRMWARE_HTTP_PORT` 和 `FIRMWARE_HTTP_PATH` 用于兼容旧 HTTP 下载地址。无需兼容时三项均留空 |

接入自有服务还需匹配数据协议和证书链。TLS 使用固件内的 `config/certs/store_ca.inc`、`config/certs/store_oss_ca.inc` 两份 DER 根证书。建议使用 HTTPS 和 WSS。HTTP 或 WS 兼容连接可能暴露传输内容。带配置的镜像和升级包请保存在本地。

提交前，在尚未叠加 SDK 的开源仓库根目录运行 [接口与日志检查脚本](scripts/check_public_api.py)。第一条命令检查目录，第二条检查 Git 暂存区。检查失败时，先核对配置、日志调用和文件清单。不要提交本地配置、原始串口日志或含服务地址的固件。

```powershell
python -I -B scripts/check_public_api.py
python -I -B scripts/check_public_api.py --index
```

## 11. 内置应用

### 11.1 游戏库与按键

| 场景 | 操作 |
| --- | --- |
| 游戏库 | 十字键或左摇杆左右选择，按住可连续移动。L1 / R1 切换全部、最近和收藏，L2 / R2 一次快移四项，到首尾停下 |
| 查找与启动 | Y 搜索，X 切换收藏，A 启动。B 清除搜索或回到全部。在全部且无搜索时，B 无操作。移除游戏需按 SELECT 进入菜单 |
| 游戏与暂停 | 短按 START 暂停，暂停主菜单按 START 或 B 继续。上下选择，A 确认，B 逐级返回。覆盖和删除存档只接受 A 确认 |
| 虚拟键盘 | A 输入，X 退格，START 提交 |

L3、R3 指垂直按下左右摇杆。系统菜单未分配快捷操作，按键自检可以识别。游戏需同时提供 `save`、`load` 回调才能保存进度。

**存档约定**　`save()` 返回进度表。`load(data)` 恢复成功时返回 `true` 或不返回值。在 `step()` 中调用 `checkpoint()` 可请求自动存档，受理后仍需等待写卡完成。`saveId` 使用 1 至 63 个英文字母、数字、下划线或短横线，不区分大小写。

启用商店后按 Y 搜索、R2 筛选、L1 / R1 快移五项，右摇杆滚动简介。不同游戏使用同名安装目录时，看清替换提示再确认。安装完成并重新扫描后可直接启动。

### 11.2 SD 目录布局

把可信的游戏包直接复制到卡根目录的 `Games`，例如 `Games/MyGame.czl`。保留原文件名，包名须与包内游戏 ID 一致，扩展名大小写均可。不要放在卡根目录或游戏子目录中。使用「本机传输 → 数据线传输」时，先在电脑上安全弹出，再退出传输。

开机、退出传输或选择「本机传输 → 扫描游戏库」时会逐个解包，安装后在游戏库按 A 启动。安装期间不要拔卡或关机，预留解包空间。成功后自动删除原包，失败保留。遇到同名目录时按 A 确认替换，按 B 跳过并保留原包，下次扫描会再次询问。游戏存档单独保存在 `Saves`，读回旧进度需要游戏沿用存档 ID 和兼容的数据格式。

```text
Games/
  MyGame/
    game.json
    MAIN.LUA
    PIXELS.BIN
    SOUND.BIN
    cover.bin     可选封面
Saves/            支持存档的游戏使用
Fonts/            可选补字字体
```

也可以按上例复制整个已解包的游戏目录，保留游戏附带的分组资源。两种安装方式都不需要联网。

## 12. 通信协议

手机辅助配网页只用于配网。数据线传输通过 USB 大容量存储访问 SD 卡。在线商店使用 HTTP 客户端查询目录并下载资源，AI 会话使用 WebSocket。

商店列表响应要求 `code` 为数字 0，`data` 为数组。英文标题和介绍支持 `titleEn`、`introEn`，也兼容 `title_en`、`intro_en`，缺少译文时使用原字段。下载和封面接口在 `data` 中返回 HTTPS 地址。字段筛选见 [store_catalog.c](d126-hubLua/application/rt-thread/md345/services/store/store_catalog.c)。

## 13. 开发环境

构建需要 Git for Windows、PowerShell 和 Python，已使用 Python 3.14 和 Pillow 13.0.0 编译。仅运行公开源码检查时，Python 3.10 及以上的标准库即可。请在纯英文、无空格的短路径展开源码，进入能看到 `build.cmd` 和 `wifi.patch` 的目录。


### 13.1 准备独立的工作目录

以下命令在源码目录旁创建 `AI-handheld-build`，需要访问原厂仓库。保留原始覆盖包，后续在工作目录内编译。不要把完整 SDK 复制回公开仓库。

```powershell
$ErrorActionPreference = 'Stop'
python -I -B scripts/check_public_api.py
if ($LASTEXITCODE) { throw '请先检查公开源码包' }
$work = '..\AI-handheld-build'
if (Test-Path -LiteralPath $work) { throw '请使用新的工作目录' }
python -m pip install Pillow==13.0.0
if ($LASTEXITCODE) { throw '请检查 Python 和 Pillow' }
git clone -c core.autocrlf=false -c core.longpaths=true --no-checkout https://gitee.com/artinchip/luban-lite.git "$work\d126-hubLua"
if ($LASTEXITCODE) { throw '无法获取 SDK' }
git -C "$work\d126-hubLua" checkout --detach 8e0607f7fa1e630a72b86e0e19f53f4bcabf2523
if ($LASTEXITCODE) { throw '请核对 SDK 提交' }
Copy-Item -Path .\d126-hubLua\* -Destination "$work\d126-hubLua" -Recurse -Force
Copy-Item -LiteralPath .\build-boot.cmd, .\build.cmd, .\发布固件.py, .\开源文件清单.txt, .\wifi.patch -Destination $work
git -C "$work\d126-hubLua" apply --whitespace=nowarn ../wifi.patch
if ($LASTEXITCODE) { throw '无线补丁未应用，请核对 SDK 提交和原文件换行' }
# SDK 是独立的 Git 仓库，单独忽略本地配置和构建日志。
Add-Content -LiteralPath "$work\d126-hubLua\.git\info\exclude" -Encoding ascii -Value @('', '*.log', 'cloudzao_local.h')
Set-Location $work
```

## 14. 编译与烧录

### 14.1 编译启动程序和应用

继续在同一个 PowerShell 窗口执行。SDK 会从 `tools/toolchain` 解压玄铁 RISC-V 工具链 V2.6.1。每个新工作目录只应用一次无线补丁。

```powershell
.\build-boot.cmd
if ($LASTEXITCODE) { throw '启动程序未编译成功' }
.\build.cmd
if ($LASTEXITCODE) { throw '应用编译或打包失败' }
```

脚本只生成文件，不会自动烧录。编译失败时查看 `d126-hubLua/boot-build.log` 和 `d126-hubLua/hub-build.log`。请保留工作目录根部的 `开源文件清单.txt`，构建脚本用它计算源码编号。

| `build/v1.0.0/` 下的文件 | 用途 |
| --- | --- |
| `烧录固件Lua/D126_HD350128_Lua_v1.0.0.img` | AiBurn 完整烧录 |
| `SD升级/ota.cpio` | 存储卡升级 |
| 两个子目录各自的 `SHA256.txt` | 核对文件内容。校验值无法证明发布者身份，请只使用可信来源 |
| `build.json` | 构建编号和校验值。串口的 16 位 `build` 值可区分同版本修订 |

### 14.2 首次烧录与开机

1. 备份重要数据，移走卡根目录的 `ota.cpio`。首次安装、同版本覆盖、更新启动程序或切换基础字库时，用 AiBurn 完整烧录匹配本板的 `.img`。
2. 开机时松开 START 和两个摇杆。进入游戏库后按 SELECT 即可打开菜单。首次默认中文，选择「语言设置 / Language」，上下选择，A 保存并切换，B 取消。语言保存在机内，换卡后仍保留。手机辅助配网页需重新加载，游戏内容和输入文字保留原文。

**后续存储卡升级** 要求同渠道、同板型、同基础字库且版本更高。将 `ota.cpio` 放到卡根目录，接电后选择「用户信息 → 固件版本 → 存储卡升级」。SD 升级不替换启动程序。升级标记表示格式代际，相同标记的固件也可能使用不同的服务配置。

### 14.3 WebUSB 网页升级

**首次启用或恢复**　备份数据并移走卡根目录的 `ota.cpio`。用数据线连接掌机的 USB 烧录口，按住 START，短按 RESET，再松开 START，进入原厂 BootROM。按原厂要求安装烧录驱动，用 AiBurn 完整烧录匹配本板、含 WebUSB 启动程序的 `.img`。只更新系统的 SD 或在线升级包不会更新启动程序。

**后续网页升级**　需要已适配此启动程序的烧录网页。Windows 可根据设备描述符匹配内置 WinUSB 驱动。USB 烧录和调试串口是两个独立接口。首次驱动匹配、网页写入及重启仍待本板实测。

1. 关闭 AiBurn，用数据线将烧录口直连电脑。松开 START，**只短按一次 RESET**。电脑完成 USB 配置后，掌机会等待网页连接，屏幕可能暂时黑屏。
2. 在桌面版 Chrome 或 Edge 打开可信的烧录网页，核对板型和镜像，按网页提示选择设备并授权。写入及校验期间保持供电和连接。回读一致后通过网页重启。
3. 若想在写入前退出，请保持掌机供电，拔掉 USB 数据线后短按 RESET。做 A/B 回退测试时也要先拔掉 USB 数据线，避免复位后进入网页升级模式。

**网页开发者**　选择配置 1、声明接口 0，使用端点 1 接收、端点 2 发送。先发 `GET_HWINFO`，核对以 `HWINFO` 开头的 108 字节载荷。仅当 `boot_stage`（`payload[40]`）为 1 时，才跳过 BootROM 下载器加载和二次连接。启动阶段仅用于选择连接流程。

写入前另行核对板型、存储介质、分区表与当前系统槽（`os` 或 `os_r`）。若有试启动待确认，或无法确定目标槽，请停止写入。禁止固定写入 `os`。只更新应用时，从镜像中提取目标分区数据，写入后校验 CRC32 并全量回读比对。

## 15. 调试与常见问题

### 15.1 串口诊断

使用 115200、8N1。默认关闭启动程序和系统的串口交互命令，开机可核对 `boot_console=log` 和 `console=log`。周期日志中，`wifi` 表示连接状态，`clock` 表示时间有效性，`cloud=1` 仅表示控制服务和校时配置齐全。仅配置商店时仍可能显示 cloud=0。即使未配置网络校时仍会读取 RTC。若 RTC 无有效时间且无法校时，屏幕显示 `--:--`。

提交故障反馈时，请提供版本、构建编号、操作步骤及相关状态码。只摘录必要的诊断行。不要上传原始日志、网络地址、设备标识、登录凭据、对话或带配置的二进制文件。

建议在游戏库空闲时只读监听，关闭自动硬件流控。打开端口可能引起复位，升级和写卡期间不要开关端口。约每 2 秒一组状态，构建编号约每 30 秒重复一次。

| 日志标记 | 先看什么 |
| --- | --- |
| `[hw] build` | 与 `build.json` 比对。同一版本号可能对应不同构建 |
| `[hw] wifi`、`[wifi]` | 按 `off / down / ap / dhcp / up` 区分关闭、未连接、热点、等待地址和已获地址。再看加入结果与 DHCP 耗时 |
| `[clock]`、`[net]` | 先检查时间有效性，再定位 DNS、连接、TLS 或 HTTP 阶段。`clock=1` 不证明断电保时 |
| `[usb]`、`[tf]` | 依次查接管、停止、挂载及扫描总数。`sd0=1` 只表示设备已注册 |
| `[game]`、`[md345]` | 查看打开结果、失败帧、存档操作及结果。`shown` 是显示计数，不能直接当作面板刷新率 |
| `[md] audio stopped` | `dropped` 是音频提交异常次数，等于队列已满的 `full` 与短写的 `short` 之和 |
| `[hw]`、`[diag]` | `vbus1` 表示外电，`chg` 表示充电，`soc` 和 `display` 分别为原始值与显示值。`NA` 表示没有有效读数。三轴任务异常看 `[diag]` |
| `[store]`、`[ai]`、`[ota]` | 启用服务后检查目录批次、安装结果、是否收到文字以及升级阶段与结果码。不要添加原始请求和响应日志 |

### 15.2 硬件自检

在游戏库按 SELECT，进入「硬件自检 / Hardware test」。只需按键、转动摇杆并观察同一页。长按 B 约 0.8 秒退出并回到菜单，短按 B 参与按键检查。进入时已按住的键要松开后重新按。电量过低时优先执行系统关机保护。

| 项目 | 操作与判读 |
| --- | --- |
| 18 键 | 逐个按下再松开，含两侧肩键、摇杆按压 L3 / R3 和两枚音量键。按住为黄，松开后变绿。18/18 只统计实体键。按键测试不改变音量 |
| 双摇杆 | 开机和进入时先松手，再各转一圈。四个方向点逐个变绿，旁边显示原始采样。摇杆方向与十字键独立计数 |
| 灯和振动 | 入页即触发，之后每 3 秒亮灯 900 毫秒、短振 120 毫秒。录音期间短振延到收音结束，灯继续工作。数字记录触发次数，灯色取决于板上灯珠 |
| 自动试音 | 空闲时每 3 秒一轮，喇叭 1 先响低音，喇叭 2 再响高音，各约 0.4 秒。核对高亮位置与实际出声侧。试音无需录音，麦克风异常时也会继续。手动录音及回放优先，结束后恢复试音 |
| X 测喇叭 1 | 拔掉耳机，音量设为 30。单独按住 X 约 0.2 秒，看到「录音中」后说“一号测试”。松手或录满 5 秒，喇叭 1 自动回放一次。未采到有效声音时，请等录音开始后再说话 |
| A 测喇叭 2 | 松开其他按键，按住 A 重新录一句“二号测试”，松手或满 5 秒从喇叭 2 回放。两路均需听清当次人声，「已播放」仅表示数据已送出。录音仅在内存中，回放结束、中止或退出即清除。静音和检测到耳机时禁止外放，音量上限 30。长按 B 退出 |
| 设备状态 | 同屏显示电量、电压、USB 和 STAT 电平、三轴原始值、耳机 ADC、TF 卡总容量（十进制 GB，保留一位小数）和蓝牙 HCI 版本。不会写卡或配对 |
| 附近 Wi-Fi | 自动扫描，按名称去重，保留最强信号并按强度降序显示，每组 6 条，超过一组每 3 秒自动轮换。手动关闭无线时保留原设置。自检无需登录或下载，分享照片前请遮挡网络名 |

### 15.3 常见问题

| 现象 | 建议检查 |
| --- | --- |
| 菜单中只有「游戏管理」 | 检查商店开关、四项商店配置和三项校时参数，确认重新编译并烧录了修改后的固件。默认开源版直接提供本地管理 |
| 开机时间显示横线 | 检查 RTC 时钟和备用供电，或按自有服务说明配置校时 |
| 设备不接受 SD 升级包 | 确认版本更高、板型与基础字库一致。首次安装和同版本替换请备份后用 AiBurn 完整烧录 |
| 无法存档 | 确认 SD 卡可写，游戏实现了两个存档回调。存档目录为卡根目录的 `Saves` |
| 耳机一直显示待确认 | 观察 PA7 原始值。有效读数低于 1024 表示未插入，高于 3072 表示已插入，中间范围或读取失败时待确认 |
| 耳机一直显示待确认 | 观察 PA7 原始值。有效读数低于 1024 表示未插入，高于 3072 表示已插入，中间范围或读取失败时待确认 |
| 自检只有一边出声 | 拔掉耳机，音量设为 30。先听自动试音，对照高亮位置检查无声侧的喇叭、接线和功放。两声都正常但人声回放异常时，再检查麦克风和录音电平 |
| 检查脚本报文件多余 | 在原始源码覆盖包中运行检查，SDK、编译日志和本地服务配置放在另一个构建目录中 |
