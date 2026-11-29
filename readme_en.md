[![Picture Badge, a round display showing a sunset over the sea](docs/assets/readme/cover.svg)](https://badge.oceansudo.com/)

[Try the interactive badge](https://badge.oceansudo.com/#try-live) · [Open the Picture Badge controller](https://badge.oceansudo.com/console/) · [GitHub Pages mirror](https://electronic-badge-project.github.io/electronic-badge/) · [Firmware releases](https://github.com/electronic-badge-project/electronic-badge/releases) · [中文](README.md)

# 电子吧唧 · Picture Badge

Turn a **Waveshare ESP32-S3-Touch-AMOLED-1.75C** into a wearable photo album. Crop a picture in your browser and send it over USB. The badge stores the image locally and can play a slideshow on battery power after you unplug it.

Two badges can also find each other over Bluetooth. Pick the games you play or agree on a custom tag. When two nearby badges have a match, the screen lights up. Sound is optional.

## Upload your first picture

1. Connect a badge running this firmware with a data-capable USB cable. Open the controller in desktop Chrome or Edge and click **连接徽章** (Connect badge). Android Chrome also supports uploads over USB.
2. Drop, paste or select a JPG, PNG or WebP. Adjust the circular crop until the subject fits. The browser prepares a 466 × 466 JPEG locally.
3. Keep the automatic empty slot selected and click **上传到徽章** (Upload). Wait for the controller to read the saved image back and verify it before disconnecting.

![Offline example of the browser crop interface](docs/assets/console-desktop.webp)

## Firmware and development

- **Existing badge:** Back up important images and settings. Export v1 RGB565 images *before* upgrading since v2 cannot read them. Use a desktop Web Serial browser for the updater. Write only the APP image at `0x10000`, maximum `0x300000` bytes. The board has a single application slot. [Update instructions (Chinese)](docs/firmware-guide.md#firmware-update)
- **Confirmed blank board:** Build the firmware, install the bootloader, partition table and application, then initialize an empty filesystem. A full filesystem upload overwrites the gallery. [First installation (Chinese)](docs/firmware-guide.md#first-install)
- **Working on the project:** The [firmware](src/) handles playback, input, storage and radar. The [controller](docs/console/) runs directly in the browser. See the [build guide (Chinese)](docs/firmware-guide.md#从源码构建) and [CI workflow](.github/workflows/ci.yml) for dependencies and test commands.

On USB power the display turns off after 15 idle seconds by default and the controller stays connected. On battery, normal manual sleep powers the badge off. Hold POWER for about two seconds to start it again. Optional radar standby keeps scanning with the display off.
