# Valet 随行

**An e-paper reader you can talk to about your book.** Valet 随行 ("Valet") is open-source firmware for the [Metalio E-Ink4 Plus](https://metalio.world/INK_4). When a passage stops you, ask an AI about the page without leaving the book, then keep reading. The rest of the time it is a pocket assistant: hold the AI key on any screen and ask.

[Try it online](https://valet.codelife.me/metalio-e-ink4-plus/?lang=en) · [Web flasher](https://valet.codelife.me/metalio-e-ink4-plus/?lang=en#flasher) · [Download firmware](https://github.com/vangie/valet-e-ink4-plus/releases) · [中文](README.md)

<p align="center">
  <img src="docs/images/valet-screens-en.png" alt="Valet: home screen, Ask this page, assistant settings" width="860"/>
</p>

> Screens from the web simulator, which matches the device UI. Book titles and assistant names are sample data. On the [project page](https://valet.codelife.me/metalio-e-ink4-plus/?lang=en) you can click through the simulator, go full screen and compare it side by side with the official design.

The device UI is available in Chinese and English. Valet's own screens and settings are bilingual. A few features are built around services in mainland China (WeChat Read, 百问 / Baiwen), as noted below.

## Features

**AI**

- **Ask this page.** While reading, tap the middle of the screen or press the AI key. Questions and answers appear in a panel over the lower part of the page, with the page text already attached. Close it and you are back on the same page.
- **Live calls.** Connect an assistant that supports real-time voice (OpenClaw or Hermes), tap *Call* and talk. You can interrupt at any time.
- **Bring your own assistant.** Save up to eight: OpenClaw, Hermes or Muse. Switch between them and the official Baiwen service whenever you like. Pair by scanning a QR code on the device with your phone.
- **Hold the AI key to ask.** This works on every screen. In standby, holding the key wakes the device straight into a question.

**Reading**

- **WeChat Read (微信读书).** Sign in and your shelf syncs: the e-paper picks up where your phone left off.
- **Your own libraries.** Subscribe to OPDS catalogues, then search and download on the device. For books that only exist as PDF, the library can convert them to EPUB first.
- **Extended font pack.** One-tap download in Settings over Wi-Fi: 100,000+ characters including rare CJK glyphs, resumable and checksum-verified.

**Everyday**

- **Automatic Wi-Fi / 4G switching.** Changing networks or SIM cards needs no restart.
- **Network proxy.** Configure Shadowsocks or Trojan on the device, with separate switches for Wi-Fi and 4G.
- **Wallpapers.** Download from the official community or use your own images. Each one can be a standby wallpaper or a reading background.

Everything in the official firmware stays: the reader, Baiwen, 4G, the app store and ELF apps. Official updates are merged regularly; Valet is currently based on official 2.0.85.

## How it differs from the official design

<p align="center">
  <img src="docs/images/valet-vs-official-en.png" alt="Valet and official home screens side by side" width="720"/>
</p>

The official visual language is unchanged: slanted blocks, pure black and white, whole-page turns. What changes is **where the assistant lives**. The first home page is *Ask* and *Call*, with your current book and today's to-dos below. The other apps move to the second page. Settings are grouped by what you want to do (Assistant, Network, Display, Reading & fonts, Sound & Bluetooth, Device), and each row shows its current value.

## Installing

### Web flasher (recommended)

1. Open the [web flasher](https://valet.codelife.me/metalio-e-ink4-plus/?lang=en#flasher) in **Chrome or Edge on a computer**.
2. Connect the device with a USB-C data cable, pick a mode and version, and click **Connect device (USB)**. In the browser's device list, choose the entry with **USB JTAG** in its name.
3. Click **Flash firmware**. The device restarts when it is done.

- **Keep settings (default).** Use with a compatible factory or Valet partition layout. The page checks the layout, downloads and verifies the matching application and resources, and updates the boot selection after writing. Wi-Fi, assistant settings and device identity are preserved.
- **Full install.** Use to reinstall or recover a device. For versions with a full image, the page writes it at `0x0`. **This resets device settings.** The same image can also be flashed in CloudZao Burner.

Both modes check the chip and flash capacity and set the write addresses automatically. Use Chrome or Edge on a computer.

### Versions

| Version | What it is |
| --- | --- |
| Stable releases | Selected by default and recommended for everyday use. |
| Preview releases such as `v1.0.0-preview` | Available for early testing. |
| `latest-build` | Built by CI from every commit to `main`. Newest features, not necessarily tested on hardware. |

Stable releases include `Metalio-E-Ink4-Plus.bin`, `resources.bin`, and a SHA-256 checksum for each. On the website, choose the version once to get both.

### Command line

With ESP-IDF or `esptool` v5+ (which supports the ESP32-S31):

```sh
# Adjust the port; on macOS it is usually /dev/cu.usbmodem*
esptool --chip esp32s31 -p /dev/cu.usbmodem1101 write-flash \
  0xd000 otadata-blank.bin \
  0x80000 Metalio-E-Ink4-Plus.bin
```

`otadata-blank.bin` is 8 KB of `0xFF`. Create it with `python3 -c "open('otadata-blank.bin','wb').write(b'\xff'*8192)"`. It makes the device boot the `ota_0` slot you just wrote. After an official OTA update the device may be running from `ota_1`, and without this step it would return to the old firmware.

### Going back to the official firmware

Download the official image from [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus) and flash it the same way. Both use the same partition table, so your settings survive.

## Building from source

You need **ESP-IDF v6.1** (target `esp32s31`), plus `Pillow` and `qoi-conv` in the IDF Python environment for resource generation.

```sh
git clone --recursive https://github.com/vangie/valet-e-ink4-plus.git
cd valet-e-ink4-plus

. ~/esp/esp-idf-v6.1/export.sh          # your IDF path
python -m pip install Pillow qoi-conv
idf.py build                             # output: build/Metalio-E-Ink4-Plus.bin
idf.py -p /dev/cu.usbmodem1101 flash monitor
```

CI builds in the `espressif/idf:release-v6.1` image, pinned to the IDF commit tested on the device; see [`.github/workflows/firmware.yml`](.github/workflows/firmware.yml). Other board profiles (`397`, and the Wi-Fi-only `-global` variants) build with `python tools/firmware/build_board.py <profile>`.

### Simulator and project page

```sh
make sim      # simulator only: http://127.0.0.1:8900/
make pages    # project page with simulator, comparison and web flasher
```

The simulator is plain HTML/JS. It talks to no device, model or gateway; voice and answers are sample data. Every firmware UI change is mirrored in the simulator so the two stay in step. Details in [`sim/README.md`](sim/README.md) (Chinese).

## Repository layout

| Path | Contents |
| --- | --- |
| `main/` | Firmware source. Valet's additions are mostly in `main/valet_*`, `main/ui/home` and `main/ui/apps/settings` |
| `sim/` | Web simulator, with both the official and the Valet design |
| `pages/` | Metalio product page source for the Valet website |
| `integrations/valet-gateway` | Gateway plugin for self-hosted assistants (submodule) |
| `tools/` | Build, asset, upstream-sync and test tools; see the [tool index](tools/README.md) |
| `docs/` | Topic documents; see the [documentation index](docs/README.md) |

## Documentation

- [Using the device](docs/device-guide.md), [keys and gestures](docs/key-bindings.md), [SD card layout](docs/sd-storage.md)
- [Technical reference](docs/technical-reference.md): hardware, pins, software architecture, partitions and protocols (the former upstream README, kept up to date)
- [ELF app development](tools/elf_app/README.md)
- Chinese only: [Valet implementation status](docs/valet-development.md), [following upstream releases](docs/upstream-sync.md)

## Hardware

ESP32-S31 dual-core RISC-V · 16 MB flash + octal PSRAM · 4.7" 684 × 1216 parallel e-paper, 16 grey levels · warm and cool front light · 4G + Wi-Fi + BLE · microphone and speaker · microSD · 7 keys including a dedicated AI key. Full specs and pin-out in the [technical reference](docs/technical-reference.md#5-hardware-specs).

## Credits and licence

Based on the official open-source firmware [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus) and released under the same [MIT licence](LICENSE). Glyphs in the extended font pack come from Xiaomi MiSans and Plangothic; their licences ship with the [font pack release](https://github.com/vangie/valet-e-ink4-plus/releases/tag/fonts-1).

Valet is a community project and is not affiliated with the device maker. You flash third-party firmware at your own risk; you can return to the official firmware at any time.
