# AI-handheld

<p align="center">
  <img src="docs/images/handheld-white.png" alt="White D126 AI handheld with twin sticks, a D-pad and four face buttons" width="720"/>
</p>

[中文](README_zn.md) | **English**

**Quick links**

- [Prepare the Luban-Lite SDK](#13-development-environment)
- [Build and flash the firmware](#14-build-and-flash)
- [Source tree and flash partitions](#9-software-architecture)
- [Lua games, saves and controls](#11-built-in-apps)
- [Store and AI configuration](#10-cloud-services-and-apis)

v1.0.0 is a **source overlay for Luban-Lite**. Start with the pinned SDK revision, then apply these files. The repository excludes the full SDK, toolchain, games, flash images, production endpoints and credentials.

---

## Contents

1. [Product overview](#1-product-overview)
2. [Core features](#2-core-features)
3. [Use cases](#3-use-cases)
4. [System architecture](#4-system-architecture)
5. [Hardware specs](#5-hardware-specs)
6. [Network architecture](#6-network-architecture)
7. [Peripherals and pins](#7-peripherals-and-pins)
8. [Schematics and docs](#8-schematics-and-docs)
9. [Software architecture](#9-software-architecture)
10. [Cloud services and APIs](#10-cloud-services-and-apis)
11. [Built-in apps](#11-built-in-apps)
12. [Protocols](#12-protocols)
13. [Development environment](#13-development-environment)
14. [Build and flash](#14-build-and-flash)
15. [Debug and FAQ](#15-debug-and-faq)

## 1. Product overview

**AI-handheld** is an open-source gaming handheld built around the ArtInChip D126. It combines a 3.45-inch 640 × 480 display with twin sticks, a D-pad and four shoulder buttons. The firmware runs on RT-Thread and stores games and saves on microSD.

Local play needs no account. Developers can configure compatible services at build time to enable the store, AI conversations or online updates.

## 2. Core features

| Setup | Available features |
| --- | --- |
| No games installed | Open the menu, change language, inspect the controls and run hardware tests |
| microSD with compatible games | Browse and play, search, mark favorites, use one automatic and three manual slots in games that support saves |
| No cloud configuration | Use local game management, Wi-Fi setup, USB transfer, device information and SD updates. The menu hides unavailable AI, account binding and online updates |
| Compatible services configured | Enable time sync, store downloads, account features, voice and text chat, or online updates as required |

## 3. Use cases

- **Players** can copy an unpacked game folder to the card. See [First boot](#14-build-and-flash) and [Controls and saves](#11-built-in-apps).
- **Game developers** can implement `save()` and `load(data)` on the game table returned by `MAIN.LUA`. Give each game a unique `saveId` and keep it stable across releases.
- **Assembly teams** can check all 18 keys, both sticks, the LED, vibration, the microphone and both speakers on [one page](#15-debug-and-faq).

## 4. System architecture

```mermaid
flowchart TD
    Boot["Bootloader · system slot"] --> Main["RT-Thread · main.c"]
    Main --> Keys["Buttons and sticks"]
    Keys --> Router["core · page and focus"]
    Router --> Pages["pages · controls and views"]
    Router --> Game["game · Lua runtime"]
    Pages --> Service["services · storage, network, tests"]
    Service --> Card["microSD · Games and Saves"]
    Game --> Card
    Pages --> UI["ui · fonts and drawing"]
    Game --> HW["drivers · display and audio"]
    UI --> HW
```

SELECT opens the menu from the library. B goes back one level and restores the previous selection. Tap START during gameplay to pause. During USB transfer, the computer owns the card. Eject it safely and exit transfer mode to remount and rescan it.

## 5. Hardware specs

| Component | V1.0 target |
| --- | --- |
| Processor and memory | D126FCR configured for 480 MHz, 16 MiB PSRAM and 16 MiB SPI NOR |
| Display | 3.45-inch NV3051F, 640 × 480, RGB888, two-lane MIPI DSI |
| Input and feedback | 18 active-low buttons, two analog sticks, status LED and vibration motor |
| Audio | ES8311, microphone, jack detection and two individually enabled mono amplifiers |
| Radio | AIC8800DL, Wi-Fi over SDIO. The Bluetooth test reads the HCI version without pairing |
| Power and motion | BQ27220 gauge, CX25601N charger and SC7A20 accelerometer |

## 6. Network architecture

```mermaid
flowchart LR
    Phone["Phone browser"] -->|Local setup| AP["Handheld access point"]
    AP --> Join["Join Wi-Fi"]
    Menu["Network settings"] --> Join
    Join --> DHCP["DHCP address"]
    DHCP --> Clock["Time sync settings"]
    Clock --> Store["Store and covers"]
    Clock --> Control["Control service"]
    Control --> Voice["AI session"]
    Control --> Account["Profile and binding"]
    Control --> OTA["Online update"]
```

Choose a Wi-Fi network on the handheld or join its access point from a phone to set up Wi-Fi. The build configuration determines which online features become available after connection.

## 7. Peripherals and pins

| Signals in pin order | D126 pins |
| --- | --- |
| D-pad Up / Down / Left / Right | PE8 / PE4 / PE5 / PE6 |
| A / B / X / Y | PE3 / PE1 / PE0 / PE2 |
| L1 / R1 / L2 / R2 | PD1 / PD2 / PD3 / PD4 |
| L3 / R3 · stick clicks | PE10 / PE11 |
| Volume + / − | PD5 / PD6 |
| SELECT / START | PD7 / PA0 |
| Left X / Y · values increase right and down | PA3 / PA2 |
| Right X / Y · values decrease right and down | PA5 / PA4 |
| UART0 TX / RX | PA0 / PA1 |
| I²C1 SCL / SDA | PC4 / PC5 |
| I²S0 DIN / DOUT / LRCK / BCLK / MCLK | PD11 / PD12 / PD13 / PD14 / PD15 |
| Amplifier enable 1 / 2 · active high | PD10 / PD24 |
| Headphone detection | PA7 (GPADC7) |
| Status LED / vibration motor | PD16 / PD25 |
| USB power sense / charge status / shutdown request | PA8 / PD0 (STAT) / PD27 |
| USB0 D− / D+ | PN0 / PN1 |
| microSD CMD / CLK / D3 / D0 / D1 / D2 | PB6 / PB7 / PB8 / PB9 / PB10 / PB11 |
| Wi-Fi SDIO / Bluetooth HCI | PE12–PE17 / PB18–PB21 |
| MIPI DSI data 0 / data 1 / clock, each − then + | PD18–19 / PD20–21 / PD22–23 |
| Panel reset / backlight | PD9 / PD17 (XPWM4) |

- I²C1 uses 7-bit addresses `0x18` for ES8311, `0x19` for the accelerometer and `0x55` for the fuel gauge. Audio directions are relative to the processor.
- START shares PA0 with BOOT and UART0 TX. Release START for normal boot. Holding it can interrupt serial output. A separate power controller handles the power key, which is outside the 18-key count.
- PA8 detects external power. PD0 reads charging status. Power can be present without active charging. The fitted LED determines the indicator color.

## 8. Schematics and docs

See the [application configuration](d126-hubLua/target/configs/d12p_d126-demo124-nor_rt-thread_md345_defconfig), [pin multiplexer](d126-hubLua/target/d12p/d126-demo124-nor/pinmux.c), [panel driver](d126-hubLua/bsp/artinchip/drv/display/panel/panel_dsi_nv3051f_640x480.c) and [partition map](d126-hubLua/target/d12p/d126-demo124-nor/pack/image_cfg.json). The full board schematic is outside this repository. Check the schematic for your revision before porting.

Original project code and build scripts use [GPL-3.0-or-later](LICENSE). Third-party software, artwork and fonts keep their respective licenses. See [notices and changes](NOTICE.md).

## 9. Software architecture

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

Paths below are relative to the [handheld application](d126-hubLua/application/rt-thread/md345/). The bootloader selects a system slot. RT-Thread starts the application, and `main.c` polls input for the system UI or the game.

| Task | Start here |
| --- | --- |
| Routing and focus | `core/hub.c` dispatches keys to the appropriate `pages/` input handler |
| Menu and language | `pages/settings/menu_input.c`, `pages/settings/settings_view.inc` and `core/hub_language.c` |
| Drawing and text | `ui/md_view.c`, `ui/hub_widgets.inc` and `ui/hub_view.inc`. Edit labels in `tools/label_text.py` |
| Hardware test | `pages/diagnostics/` for interaction, `services/diagnostics/` for measurements, `drivers/` for hardware access |
| Library and runtime | `game/library.c` scans games. `game/md_core.c` and `game/cart.c` run them |
| Save files | `services/storage/md_saves.c` handles requests and `game/cart_save.c` writes card data |
| Store | `pages/store/` handles input and rendering. `services/store/` owns the catalog, cache, downloads and installation. See `store_download.c` for retries |
| Account, chat and upgrades | `services/account/`, `services/ai/` and `services/ota/` use the network and clock services |
| Configuration | `config/` contains service settings, feature switches and trust anchors |
| Outside the application | [Bootloader](d126-hubLua/application/baremetal/bootloader/), [board profiles](d126-hubLua/target/configs/) and [Wi-Fi patch](wifi.patch) |

**Fonts** come from the SDK's `NotoSansSC-Regular.ttf`. The generator in `tools/make_fonts.py` creates text and button glyphs without installed Windows fonts. Add missing glyphs to `tools/font_patch.txt` before rebuilding, or put a trusted TTF in `Fonts` and rescan. The firmware prefers `extra.ttf` for missing characters. If the SHA-256 of `game_font.bin` changes, perform a full flash.

### SPI NOR layout

| Partition | Offset | Size | Purpose |
| --- | --- | --- | --- |
| `spl` | `0x000000` | 512 KiB | Bootloader |
| `env` | `0x080000` | 128 KiB | Boot environment |
| `env_r` | `0x0A0000` | 128 KiB | Backup environment |
| `userid` | `0x0C0000` | 256 KiB | Device data |
| `os` | `0x100000` | 4 MiB | System slot A |
| `rodata` | `0x500000` | 6 MiB | Base font |
| `os_r` | `0xB00000` | 4 MiB | System slot B |
| `data` | `0xF00000` | 512 KiB | Local settings |

The last 512 KiB starting at `0xF80000` are outside the partition table. An image may contain only some partitions. An update writes to the inactive system slot. The bootloader tries the new slot and falls back if the boot limit is reached without confirmation. Keep power connected during writes.

## 10. Cloud services and APIs

Configure services in code, rebuild and flash. The firmware does not read server settings from the card. Without a store, **Manage games** offers local search, favorites and launch. B clears a search, returns to All, then returns to the menu. With no games, press A to open transfer options.

The four switches in [api_endpoints.h](d126-hubLua/application/rt-thread/md345/config/api_endpoints.h) default to `1`. Set a switch to `0` to disable the corresponding module. Each feature also checks that all required settings are present.

| Switch | Controls |
| --- | --- |
| `D126_ENABLE_STORE` | Online store, with local game management as the fallback |
| `D126_ENABLE_AI` | AI chat |
| `D126_ENABLE_PROFILE` | Device binding and profile |
| `D126_ENABLE_ONLINE_OTA` | Online updates. SD updates remain available |

The [public template](d126-hubLua/application/rt-thread/md345/config/cloudzao_endpoints.h) contains 18 empty definitions. In a **separate SDK build directory**, create `config/cloudzao_local.h` under the handheld application. Copy all 18 definitions, keep the names and quotes, and leave unused values empty. Keep the public template unchanged. For older checkouts, start with a clean workspace and move local overrides to the new `config/` directory. Rebuild with `.\build.cmd`.

| Service | Required settings |
| --- | --- |
| Time | `NTP_NUMERIC` is an IPv4 address. `NTP_FIRST` and `NTP_SECOND` are hostnames. All three are required for network time, the store and the control service |
| Store | `STORE_HOST` excludes the scheme. Paths start with a slash. `STORE_PATH` contains a `%u` page index starting at zero, 100 entries per request. `STORE_DOWNLOAD` and `STORE_COVER` each contain a `%s` game identifier |
| Control | Set `CONSOLE_HOST`, `CONSOLE_PATH` with a trailing slash and the relative `CONSOLE_ACTIVATE_SUFFIX`. AI and online updates require this service. The server supplies the AI session address |
| Profile | Configure the control service plus `DEVICE_HOST`, `DEVICE_PATH` without a trailing slash or query, `DEVICE_FULL_QUERY` and `DEVICE_INCREMENTAL_QUERY` starting with a question mark, and `DEVICE_ACK_SUFFIX`. The profile response supplies the avatar address |
| Legacy firmware source | Leave `FIRMWARE_HTTP_HOST`, `FIRMWARE_HTTP_PORT` and `FIRMWARE_HTTP_PATH` empty unless a legacy HTTP download source is required |

Match the protocol and certificate chain of your backend. TLS uses the DER trust anchors in `config/certs/store_ca.inc` and `config/certs/store_oss_ca.inc`. Prefer HTTPS and WSS. Legacy HTTP and WS traffic can expose content. Keep configured images and update packages private.

Before committing, run the [API and log checker](scripts/check_public_api.py) in the public repository before applying the SDK. The first command checks the directory and the second checks the Git index. If a check fails, review configuration, logging calls and the file list. Keep local settings, raw logs and configured firmware out of Git.

```powershell
python -I -B scripts/check_public_api.py
python -I -B scripts/check_public_api.py --index
```

## 11. Built-in apps

### 11.1 Library and controls

| Screen | Controls |
| --- | --- |
| Library | D-pad or left stick to move. Hold to repeat. L1 / R1 change tabs. L2 / R2 move four places and stop at the ends |
| Find and play | Y searches, X toggles a favorite, A launches. B clears a search or returns to All. From All with no search, B does nothing. Use SELECT to access Remove |
| Game | Tap START to pause. On the top pause page, START or B resumes. Use Up and Down, A to confirm and B to go back. Only A can confirm a save overwrite or deletion |
| Keyboard | A types, X deletes the previous character, START submits |
| Online store | Y searches, R2 filters, L1 / R1 move five entries and the right stick scrolls the description. Confirm before replacing a same-named folder. Launch after installation and rescan |

L3 and R3 mean pressing the sticks. They have no system shortcuts and can be checked in the hardware test. Saves require both `save` and `load` callbacks. Games without the callbacks remain playable.

**Save contract**　Return a table from `save()`. A successful `load(data)` returns `true` or no value. Call `checkpoint()` during `step()` to request an automatic save. Acceptance does not mean the card write has finished. A `saveId` is case insensitive and accepts 1–63 ASCII letters, digits, underscores or hyphens.

### 11.2 SD layout

Copy trusted packages directly into `Games` at the card root, for example `Games/MyGame.czl`. Keep the original file name. The base name must match the game ID inside the package. Both `.czl` and `.CZL` work. Packages at the card root or inside subfolders are ignored. After USB transfer, safely eject the drive on the computer before exiting transfer on the handheld.

The handheld installs packages at startup, on leaving USB transfer or when you scan the library from the transfer menu. Leave room for extraction and keep the card inserted and power on. A successful installation removes the package. A failed one keeps it. If a folder exists, press A to confirm replacement or B to skip and keep both the existing game and the package. The next scan will ask again. Press A in the library to play. Saves stay in `Saves`. Loading earlier progress requires the same save ID and a compatible format.

```text
Games/
  MyGame/
    game.json
    MAIN.LUA
    PIXELS.BIN
    SOUND.BIN
    cover.bin     optional cover
Saves/            for games that implement saves
Fonts/            optional fallback fonts
```

You can also copy a complete unpacked game folder as shown above. Keep any additional resource groups. Both methods work offline.

## 12. Protocols

The phone page provisions Wi-Fi locally. USB mass storage provides access to the card. The store uses the HTTP client for the catalog and downloads. AI sessions use WebSocket.

A catalog response needs numeric `code` equal to zero and a `data` array. Titles and descriptions accept `titleEn` and `introEn` or `title_en` and `intro_en`. Missing translations fall back to the original fields. Cover and download requests return an HTTPS address in `data`. See [store_catalog.c](d126-hubLua/application/rt-thread/md345/services/store/store_catalog.c).

## 13. Development environment

Use Git for Windows, PowerShell and Python. The tested environment uses Python 3.14 and Pillow 13.0.0. The public checker needs only Python 3.10 or later. Start in the repository root with `build.cmd` and `wifi.patch` visible. Use a short ASCII path without spaces.


### 13.1 Prepare a clean workspace

These commands fetch the pinned SDK in a sibling directory. Keep the public source overlay separate. When migrating from a flat application directory, move your own changes into the new layout after creating the clean workspace.

```powershell
$ErrorActionPreference = 'Stop'
python -I -B scripts/check_public_api.py
if ($LASTEXITCODE) { throw 'Check the source overlay' }
$work = '..\AI-handheld-build'
if (Test-Path -LiteralPath $work) { throw 'Choose a new workspace' }
python -m pip install Pillow==13.0.0
if ($LASTEXITCODE) { throw 'Check Python and Pillow' }
git clone -c core.autocrlf=false -c core.longpaths=true --no-checkout https://gitee.com/artinchip/luban-lite.git "$work\d126-hubLua"
if ($LASTEXITCODE) { throw 'SDK clone failed' }
git -C "$work\d126-hubLua" checkout --detach 8e0607f7fa1e630a72b86e0e19f53f4bcabf2523
if ($LASTEXITCODE) { throw 'Check the pinned SDK revision' }
Copy-Item -Path .\d126-hubLua\* -Destination "$work\d126-hubLua" -Recurse -Force
Copy-Item -LiteralPath .\build-boot.cmd, .\build.cmd, .\发布固件.py, .\开源文件清单.txt, .\wifi.patch -Destination $work
git -C "$work\d126-hubLua" apply --whitespace=nowarn ../wifi.patch
if ($LASTEXITCODE) { throw 'Wi-Fi patch failed. Check the pinned SDK revision and line endings.' }
# Exclude local settings and logs in the separate SDK checkout.
Add-Content -LiteralPath "$work\d126-hubLua\.git\info\exclude" -Encoding ascii -Value @('', '*.log', 'cloudzao_local.h')
Set-Location $work
```

## 14. Build and flash

### 14.1 Build the bootloader and application

In the same PowerShell window, run both commands below. The SDK extracts the Xuantie RISC-V V2.6.1 toolchain from `tools/toolchain`. Apply the wireless patch once per clean workspace.

```powershell
.\build-boot.cmd
if ($LASTEXITCODE) { throw 'Bootloader build failed' }
.\build.cmd
if ($LASTEXITCODE) { throw 'Application build or packaging failed' }
```

The scripts generate files without flashing. If the build fails, inspect `d126-hubLua/boot-build.log` and `d126-hubLua/hub-build.log`. Keep `开源文件清单.txt` in the build root. It contributes to the build ID.

| File under `build/v1.0.0/` | Purpose |
| --- | --- |
| `烧录固件Lua/D126_HD350128_Lua_v1.0.0.img` | Full image for AiBurn |
| `SD升级/ota.cpio` | SD update package |
| `SHA256.txt` in each output directory | Integrity check. Obtain images from a trusted source |
| `build.json` | Digests and the 16-character build ID reported over UART |

### 14.2 First flash and boot

1. Back up your games and saves. Remove any `ota.cpio` from the card root. Use AiBurn and a matching full image for a first installation, same-version reinstall, new bootloader or changed base font.
2. Release START and both sticks before normal boot. The first boot defaults to Chinese. In the library, press SELECT, choose **语言设置 / Language**, choose English and press A. B cancels. Language persists across card changes. Reload the phone setup page to refresh its language. Games and user input keep their original text.

**SD updates** require a newer version, matching board, channel and base font. Place `ota.cpio` at the card root, connect power and use the SD update option in Profile under the firmware version. SD updates leave the bootloader in place. Matching package formats do not guarantee identical cloud settings.

### 14.3 WebUSB updates

**First installation or recovery** · Back up your data and remove `ota.cpio` from the SD card root. Connect a data cable to the handheld’s USB flashing port. Hold START, tap RESET, then release START to enter the factory BootROM. Follow the vendor’s driver instructions and use AiBurn to flash a matching full `.img` with the WebUSB bootloader. System-only SD and online updates leave the bootloader unchanged.

**Subsequent browser updates** · The flashing page must support this bootloader. Windows can use the device descriptors to select its built-in WinUSB driver. USB flashing and serial diagnostics use separate interfaces. First-time driver matching, browser writes and reboot still need testing on this board.

1. Close AiBurn and connect the flashing port directly to your computer with a USB data cable. Leave START released and **tap RESET once**. Once USB configuration completes, the handheld waits for the browser. The screen may stay dark.
2. Open a trusted flashing page in desktop Chrome or Edge. Check the board and image, select the device and grant access. Keep power and USB connected throughout writing and verification. Reboot from the page once the readback matches.
3. To return to the library **before writing starts**, keep the handheld powered, disconnect the USB data cable and tap RESET. Also disconnect the data cable before testing A/B rollback to keep resets from entering WebUSB mode.

**For web developers** · Select configuration 1, claim interface 0, receive on endpoint 1 and send on endpoint 2. Issue `GET_HWINFO` and check for a 108-byte payload starting with `HWINFO`. Skip the BootROM downloader and second connection only when `boot_stage` (`payload[40]`) is 1. The boot stage selects the connection flow only.

Before writing, verify the board, storage medium, partition table and active system slot (`os` or `os_r`). Stop if a trial boot is pending confirmation or the target slot is unclear. Never hardcode `os` as the destination. For an application update, extract only the target partition data. Check CRC32 and compare the full readback.

## 15. Debug and FAQ

### 15.1 Serial diagnostics

Use receive-only monitoring at **115200 baud, 8N1**, with automatic hardware flow control disabled. Open the port while the library is idle. Opening it can reset the board. Avoid opening or closing it during updates or card writes. Interactive commands are disabled in the bootloader and system. Look for `boot_console=log` and `console=log`.

Status records arrive roughly every two seconds. The build ID repeats about every 30 seconds.

| Marker | How to interpret it |
| --- | --- |
| `[hw] build` | Compare with `build.json` to distinguish revisions of the same version |
| `[hw] wifi`, `[wifi]` | `off / down / ap / dhcp / up` mean disabled, disconnected, access point, waiting for an address and address obtained. Check join result and DHCP time |
| `[clock]`, `[net]` | Check time validity, then DNS, connection, TLS and HTTP stages. `clock=1` does not prove clock retention after shutdown |
| `[usb]`, `[tf]` | Check USB start, stop, card mount and scan count in order. `sd0=1` only indicates device registration |
| `[game]`, `[md345]` | Look at the open result, failed frame, save operation and result. `shown` counts displayed frames, not the panel refresh rate |
| `[md] audio stopped` | `dropped` counts queue-full events and short writes. Inspect `full` and `short` separately |
| `[hw]`, `[diag]` | `vbus1` is external power, `chg` is charging, `soc` is the gauge value and `display` is the displayed level. `NA` means unavailable. Check `[diag]` for accelerometer task errors |
| `[store]`, `[ai]`, `[ota]` | Check catalog batches, installation results, presence of text and update stage codes. Keep request and response bodies out of logs |

`cloud=1` means the control service and clock settings are present. A store-only build can report `cloud=0`. For bug reports include the version, build ID, steps, expected behavior and necessary status codes only. Never post raw logs, addresses, device IDs, credentials, conversations or configured binaries.

### 15.2 Hardware test

From the library, press SELECT and open **Hardware test**. Release the key used to enter. Hold B for about 0.8 seconds to return. A short B press participates in the test. Low-battery shutdown protection takes priority.

| Check | Procedure |
| --- | --- |
| 18 keys | Press and release each button including shoulders, stick clicks and volume keys. Yellow means held and green means tested. Volume presses do not change the level here |
| Sticks | Start with both sticks released. Rotate each stick until its four markers turn green. Values are raw samples |
| LED and motor | A 900 ms light pulse and a 120 ms vibration start on entry and repeat every three seconds. Vibration waits during recording. Counters show triggers |
| Automatic speaker test | Every three seconds while idle, speaker 1 plays a low tone and speaker 2 plays a higher tone. Each lasts about 0.4 seconds. Match each sound to the highlighted speaker. The tones work independently of the microphone and pause during recording and voice playback |
| Speaker 1 | Unplug headphones and set the volume to 30 before entering. Hold X for about 0.2 seconds until recording starts. Speak and release to play once through speaker 1. Playback starts automatically after five seconds. If the clip is empty, wait for recording to start before speaking |
| Speaker 2 | Release all keys, then hold A to record a new phrase. Release or wait five seconds. Listen for the second phrase through speaker 2 alone. Playback status confirms data transfer only |
| Audio privacy | The clip stays in RAM and is cleared after playback, interruption or exit. Mute or connected headphones prevent speaker playback. Test volume is capped at 30 |
| Device state | Inspect battery, external power, STAT, acceleration, headphone ADC, total card capacity in decimal GB to one decimal place and Bluetooth HCI version. The test neither writes to the card nor pairs devices |
| Nearby Wi-Fi | The list groups duplicate names, keeps the strongest signal and shows six entries at a time. Groups rotate every three seconds. Wi-Fi stays off if disabled. Cover network names before sharing photos |

### 15.3 FAQ

| Symptom | First check |
| --- | --- |
| Manage games appears instead of a store | This is expected by default. For a custom store, check its switch, four store settings and three time settings, then rebuild and flash |
| The clock shows `--:--` | Check RTC supply and clock or configure network time. The firmware reads the RTC even without network time |
| SD update refused | Check the version, board and font. Back up and use AiBurn for the same version |
| No save option | Check that the game implements both callbacks and the card is writable. Progress goes into `Saves` |
| Headphone state stays unknown | Check PA7. Valid readings below 1024 indicate unplugged and above 3072 indicate inserted. Other readings or a failed read leave the state unknown |
| Only one speaker is audible | Remove headphones and set the volume to 30. Listen for both automatic tones. Check the silent side's speaker, wiring and amplifier. If both tones work but speech playback fails, check the microphone and recording level |
| Checker reports extra files | Run it in the clean overlay. Keep the SDK, logs and local settings in the separate workspace |
