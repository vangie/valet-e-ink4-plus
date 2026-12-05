# Valet 随行

**能和你聊书的墨水屏阅读器。** Valet 随行是 [Metalio E-Ink4 Plus](https://metalio.world/INK_4) 的开源固件：读到不懂的地方，带着书页问 AI，问完接着读；平时它也是随身助手，长按实体 AI 键就能提问。

[在线体验](https://codelife.me/valet-e-ink4-plus/) · [网页刷写](https://codelife.me/valet-e-ink4-plus/#flasher) · [下载固件](https://github.com/vangie/valet-e-ink4-plus/releases) · [English](#english)

<p align="center">
  <img src="docs/images/valet-screens.png" alt="Valet 随行：首页、问这一页、助手设置" width="860"/>
</p>

> 上图来自网页模拟器，和设备上的界面一致。模拟器在[项目主页](https://codelife.me/valet-e-ink4-plus/)可以直接点按，全屏后还能和官方设计并排对比。

## 功能

**AI**

- **问这一页**：读书时点屏幕中间或短按 AI 键，问答在书页下方的悬窗里进行，正文已经带上；问完收起，回到原页。
- **实时通话**：接入支持实时语音的 OpenClaw 或 Hermes，点「通话」就能聊，可以随时插话。
- **绑定自己的智能助理**：最多保存八个，OpenClaw、Hermes、Muse 都行，和官方的百问随时切换。手机扫设备上的二维码完成配对。
- **长按 AI 键就提问**：任何一屏都可以；待机时长按，设备醒来直接进入提问。

**阅读**

- **微信读书**：登录后书架同步，手机读到哪，墨水屏从哪接着读。
- **自己的书源**：订阅 OPDS 书库，在设备上搜书、下载；只有 PDF 的书可以让书库转成 EPUB 再下载。
- **扩展字库**：连上 Wi-Fi 在设置里一键下载（10 万多字，含生僻字），断点续传、校验完整性。

**日常**

- **Wi-Fi 和 4G 自动切换**，换网络、换 SIM 卡不用重启。
- **网络代理**：设备上直接配置 Shadowsocks / Trojan，Wi-Fi 和 4G 分别开关。
- **壁纸**：从官方社区下载，或用自己的图；每张可以设成待机壁纸或阅读背景。

官方固件的阅读器、百问、4G、应用商店、ELF 应用等功能全部保留，定期合并官方更新（当前基于官方 2.0.85）。

## 和官方设计的区别

<p align="center">
  <img src="docs/images/valet-vs-official.png" alt="随行设计和官方设计的首页对比" width="720"/>
</p>

官方的斜切、黑白、整页翻没有换。换的是**助手在哪一层**：首页第一屏就是「提问」和「通话」，下面是接着读和今天的待办；其他应用移到第二屏。设置按要做的事分成六组（助手、网络、显示、阅读与字库、声音与蓝牙、设备），每一项直接写着当前的值。

## 刷入固件

### 网页刷写（推荐）

1. 用电脑上的 **Chrome 或 Edge** 打开 [网页刷写](https://codelife.me/valet-e-ink4-plus/#flasher)。
2. 用 USB-C 数据线连上设备，选好版本，点「连接设备」，在弹出的列表里选名字带 **USB JTAG** 的那一项。
3. 点「开始刷入」，完成后设备自动重启。

网页刷写只写应用分区，**已保存的 Wi-Fi、助理配置和设备身份都会保留**；也不改分区表和 Bootloader。手机、Safari、Firefox 不支持 WebSerial，不能用网页刷写。

### 版本

| 版本 | 说明 |
| --- | --- |
| `v1.0.0-preview` 等正式标签 | 在设备上验证过的版本，推荐使用 |
| `latest-build` | `main` 分支每次提交后由 CI 自动构建，功能最新，未必经过实机验证 |

固件文件是 `Metalio-E-Ink4-Plus.bin`，附带 SHA-256 校验文件。

### 命令行刷写

已经装好 ESP-IDF 或 `esptool`（v5 以上，支持 ESP32-S31）时：

```sh
# 端口按自己的电脑改，macOS 上一般是 /dev/cu.usbmodem*
esptool --chip esp32s31 -p /dev/cu.usbmodem1101 write-flash \
  0xd000 otadata-blank.bin \
  0x80000 Metalio-E-Ink4-Plus.bin
```

`otadata-blank.bin` 是 8 KB 的全 `0xFF` 文件，用 `python3 -c "open('otadata-blank.bin','wb').write(b'\xff'*8192)"` 生成，让设备从刚写入的 `ota_0` 启动。官方固件 OTA 升级后可能在 `ota_1` 上运行，不写它设备会回到旧固件。

### 刷回官方固件

到 [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus) 下载官方固件，用同样的方法写入即可。两边分区表相同，配置不会丢。

## 从源码构建

需要 **ESP-IDF v6.1**（目标芯片 `esp32s31`），资源生成还要 IDF Python 环境里的 `Pillow` 和 `qoi-conv`。

```sh
git clone --recursive https://github.com/vangie/valet-e-ink4-plus.git
cd valet-e-ink4-plus

. ~/esp/esp-idf-v6.1/export.sh          # 按本机路径
python -m pip install Pillow qoi-conv
idf.py build                             # 产物：build/Metalio-E-Ink4-Plus.bin
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

CI 使用 `espressif/idf:release-v6.1` 镜像，并固定在设备上验证过的 IDF 提交，见 [`.github/workflows/firmware.yml`](.github/workflows/firmware.yml)。其他板型（`397`、国际版 `-global`）用 `python tools/firmware/build_board.py <配置>` 构建。

### 模拟器和项目主页

```sh
make sim      # 只跑模拟器：http://127.0.0.1:8900/
make pages    # 项目主页（含模拟器、对比、刷写页）
```

模拟器是纯 HTML/JS，不连设备、模型和网关，语音和回答都是假数据。固件界面的每一处改动都会同步到模拟器，两边保持一致。说明见 [`sim/README.md`](sim/README.md)。

## 目录

| 位置 | 内容 |
| --- | --- |
| `main/` | 固件源码。Valet 新增的部分主要在 `main/valet_*`、`main/ui/home`、`main/ui/apps/settings` |
| `sim/` | 网页模拟器（官方设计 / 随行设计两套界面） |
| `pages/` | 项目主页（GitHub Pages） |
| `integrations/valet-gateway` | 自建助理的网关插件（submodule） |
| `tools/` | 构建、资源、上游同步、测试工具，见 [工具索引](tools/README_zn.md) |
| `docs/` | 专题文档，见 [文档索引](docs/README_zn.md) |

## 文档

- [设备使用](docs/device-guide_zn.md)、[按键与手势](docs/key-bindings_zn.md)、[SD 卡目录](docs/sd-storage_zn.md)
- [Valet 实现进度与验证边界](docs/valet-development.md)
- [技术参考](docs/technical-reference_zn.md)：硬件规格、引脚、软件架构、分区、协议（原官方 README，持续更新）
- [跟进官方更新](docs/upstream-sync.md)
- [ELF 应用开发](tools/elf_app/README_zn.md)

## 硬件

ESP32-S31 双核 RISC-V · 16 MB Flash + 八线 PSRAM · 4.7 英寸 684 × 1216 并行墨水屏，16 级灰阶 · 冷暖双色前光 · 4G 全网通 + Wi-Fi + BLE · 麦克风和扬声器 · microSD · 7 个按键（含专用 AI 键）。完整规格和引脚见[技术参考](docs/technical-reference_zn.md#5-硬件规格)。

## 致谢与许可

基于 [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus) 官方开源固件，沿用其 [MIT 许可](LICENSE)。扩展字库的字形来自小米 MiSans 和遍黑体（Plangothic），各自的许可随[字库发布](https://github.com/vangie/valet-e-ink4-plus/releases/tag/fonts-1)附带。

Valet 随行是社区项目，与设备厂商无隶属关系。刷入第三方固件的风险由使用者自行承担；需要时可以随时刷回官方固件。

---

## English

**Valet 随行** is open-source firmware for the [Metalio E-Ink4 Plus](https://metalio.world/INK_4) e-paper reader. Ask an AI about the page you are reading without leaving the book, talk to your own assistant (OpenClaw, Hermes or Muse) in real time, sync your WeChat Read shelf, browse OPDS libraries, and switch between Wi-Fi and 4G without restarting. Everything in the official firmware stays, and official updates are merged regularly (currently 2.0.85).

- **Try it:** the [online simulator](https://codelife.me/valet-e-ink4-plus/) runs in any browser and can be shown side by side with the official design.
- **Install:** open the [web flasher](https://codelife.me/valet-e-ink4-plus/#flasher) in desktop Chrome or Edge, connect the device over USB-C, pick a version and flash. Wi-Fi, assistant settings and device identity are kept. Builds are also on [Releases](https://github.com/vangie/valet-e-ink4-plus/releases): tagged versions are device-tested, `latest-build` is built by CI from `main`.
- **Build:** ESP-IDF v6.1, target `esp32s31`; `idf.py build` produces `build/Metalio-E-Ink4-Plus.bin`. See the commands above.
- **Docs:** [technical reference](docs/technical-reference.md) (hardware, pins, architecture, partitions; the former upstream README) and the [documentation index](docs/README.md).

MIT licensed, based on [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus). A community project, not affiliated with the device maker.
