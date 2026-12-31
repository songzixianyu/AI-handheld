# 来源和变更说明

本目录为 AI-handheld D126 的源码覆盖包。除另有说明外，本项目自有代码和构建脚本采用 [GNU GPL 第 3 版或更高版本](LICENSE)（GPL-3.0-or-later）。修改及重新分发时请保留版权和许可声明，注明变更和日期。分发受 GPL 覆盖的程序或修改版本时，请按该许可向接收者提供相应源码。第三方文件沿用各自的版权和许可。

## 掌机与第三方组件

| 文件或组件 | 来源及说明 |
|---|---|
| 掌机自研代码 | [GNU GPL 第 3 版](LICENSE)或更高版本 |
| 带 Apache-2.0 标记的文件 | 保留 ArtInChip、RT-Thread 等作者声明和 [Apache License 2.0](LICENSES/Apache-2.0.txt) |
| Lua、Opus、二维码与图像解码 | 分别见应用目录内 lua/lua.h、opus/COPYING、third_party/qrcodegen.c 和 third_party/stb_image.h 中的原始声明 |
| 启动器图形标识 | xingzhi-ai-470，见应用 tools/cloudzao-logo.LICENSE.txt。图形许可与商标权分开 |
| 界面字形与基础字库 | 由 SDK 中的 Noto Sans SC 在本地生成，字体及衍生字形见 [SIL OFL 1.1](LICENSES/OFL-1.1.txt)。Copyright 2014-2021 Adobe，保留字体名 Source。包内不含 TTF |

## 原厂 SDK 变更范围

本次适配于 2026-12-31 复核，基于 ArtInChip Luban-Lite 提交 `8e0607f7fa1e630a72b86e0e19f53f4bcabf2523`。原作者信息见上游各文件头和 SDK ReadMe.md。对照该提交，已在改动的 42 个 Apache-2.0 覆盖文件和无线补丁涉及的 1 个 Apache-2.0 文件中标明本项目的修改。应用目录是 `d126-hubLua/application/rt-thread/md345`。

- application/baremetal/bootloader 和 packages/artinchip/env 涉及启动槽、回退、环境变量与串口行为。启动程序和 CherryUSB 的 D126 WebUSB 支持基于 ArtInChip 提供的适配补丁，包含外部复位探测、WinUSB 描述符和分区操作修订。
- application/rt-thread/md345 提供掌机菜单、显示、音频、存储、Lua 运行时、配网与可配置云服务。
- target、bsp、win_cmd.bat 和 tools 提供板级引脚、时钟、显示、音频、Flash、构建与打包适配。
- kernel/rt-thread 和 packages/third-party/cherryusb 包含网络、存储卡和 USB 传输适配。DHCP 服务保留 [dhcp_server_raw.c](d126-hubLua/kernel/rt-thread/components/net/lwip-dhcpd/dhcp_server_raw.c) 文件头中的版权、三项再分发条件和免责声明。
- wifi.patch 仅列出相对上述 SDK 的 AIC8800 无线适配改动，包括连接状态、地址和调试输出。原厂驱动位于 SDK 的 bsp/peripheral/wireless/aic8800 下。各文件保留其原有声明，无线补丁不更改上游许可。

原厂 SDK、编译器及链接到镜像的其他组件由构建者单独取得，包括 FreeType、JPEG、miniz、mbedTLS 与无线组件。发布编译产物前，请按实际使用的组件核对相应许可和提供源码的要求。
