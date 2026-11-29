# 固件安装与开发指南

[返回项目首页](../README.md)

<a id="firmware-update"></a>

## 更新已有徽章

日常传图不用刷机。升级前备份重要图片和设置。**从 v1 升级尤其要先导出旧图**：v1 保存的是 RGB565，v2 无法读取。趁 v1 还能运行时导出并核验备份，升级后用控制台重新导入。

1. 用支持 Web Serial 的**桌面浏览器**打开控制台，在固件更新区点「获取最新稳定版固件」，或选择自己构建的 `firmware.bin`。核对设备型号和版本；在线固件会从本站同步镜像获取并对照 `current.json` 与 `SHA256SUMS` 检查 SHA-256。网页刷写工具随本站同源提供，不依赖第三方 CDN。
2. 断开控制台的普通连接。按住 **BOOT**，按一下并松开 **RESET/EN**，再松开 **BOOT**，设备就进入下载模式。
3. 阅读页面上的两项确认，点「仅写入 APP 固件」。保持供电和 USB 连接，直到写入完成。
4. 松开 BOOT，按一下 RESET/EN 重启，再连接控制台，检查设备状态和图库。

**已有设备只写 APP**，地址是 `0x10000`，上限是 `0x300000` 字节。这个范围保留图库、设置、引导程序和分区表。设备只有一个应用分区，刷写中断需要重新进入下载模式重刷。已有设备请勿运行整套 `upload`、`uploadfs` 或整片擦除。

<details>
<summary>已经构建好固件，想从命令行更新</summary>

核对板型、镜像大小和串口，关闭占用串口的程序，进入下载模式。以下示例需要本机已安装 esptool；把串口换成自己的设备端口。

```sh
python -m esptool --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write-flash 0x10000 .pio/build/picture-badge/firmware.bin
```

</details>

## 从源码构建

在仓库根目录运行以下命令。需要 Git、Python 和网络；建议在 Python 虚拟环境中安装与发布流程一致的 PlatformIO。下面的克隆步骤适合尚无 `vendor/waveshare` 的工作区；已有检出时先检查本地改动和版本。

```sh
python -m pip install platformio==6.2.0
mkdir -p vendor
git clone --filter=blob:none --sparse https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.75C.git vendor/waveshare
git -C vendor/waveshare sparse-checkout set examples/arduino
git -C vendor/waveshare checkout --detach 6d19f7e16fb9a3be219e9eed43ca9eb56c88d01c
pio run -e picture-badge
```

平台版本固定为 pioarduino `55.03.312-1`。成功后应用镜像位于 `.pio/build/picture-badge/firmware.bin`。到这一步只完成了编译。

<a id="first-install"></a>

## 首次安装到确认空白的新板

这一步会写入引导程序、分区表、应用和一个空图库。**仅用于确认没有数据要保留的空白板**。先完成上面的构建，关闭占用串口的程序，把示例端口换成实际端口。

```sh
pio run -e picture-badge --target upload --upload-port /dev/ttyACM0
```

接着在项目根目录创建空的 `data/`，用它生成初始文件系统。下面的命令会在创建目录成功后才执行第二步。若 `data/` 已存在，请先人工检查；仅在确认目录为空且目标仍是空白板时，才单独执行第二行。**`uploadfs` 会覆盖设备文件系统。**

```sh
mkdir data &&
    pio run -e picture-badge --target uploadfs --upload-port /dev/ttyACM0
```

## 想改代码，从哪里看？

| 位置 | 内容 |
| --- | --- |
| [src/](../src/) | 徽章固件。播放、触摸、图片存储和雷达都在设备上运行。 |
| [docs/console/](console/) | 网页控制台。图片裁切、串口传输、固件更新都在浏览器里完成。 |
| [docs/](./) | 项目介绍页和可操作的徽章模型，也是 Cloudflare Pages（`badge.oceansudo.com`）与 GitHub Pages 的站点源码。 |
| [tests/](../tests/) | C++ 主机测试和 Node 测试。[CI 工作流](../.github/workflows/ci.yml)列出了编译各测试所需的源文件。 |

本地看网页，用 `python3 -m http.server 8000 --bind 127.0.0.1 --directory docs` 启动，再打开 [本地控制台](http://localhost:8000/console/)。运行网页协议和模拟器测试用 `node --test tests/test_*.mjs`。稳定版固件由[发布工作流](../.github/workflows/release-firmware.yml)构建，[Pages 工作流](../.github/workflows/pages.yml)把网页和最新稳定版固件镜像同步部署到 GitHub Pages 与 Cloudflare Pages。

<details>
<summary>传图协议、性能和权限</summary>

- 上传时设备先回 `READY`，每收到 4096 字节回一次 `ACK`（最后一块可以更短）。校验和 JPEG 解码通过后，设备才用临时文件替换目标图片。下载时网页按 `DATA <长度> <CRC>` 读取指定字节数并校验。实现见[串口模块](console/badge_serial.mjs)。
- 旧版实测记录中，42 张自然照片的读取、校验、解码和颜色转换耗时约 228–284 毫秒/张，计入直接显示和确认约 301–356 毫秒/张。帧缓冲和工作帧约占 2.07 MiB，另有 4 KiB JPEG 解码工作区。
- 只向信任的站点授权 USB。浏览器按协议、主机名和端口保存串口权限；独立域名（如 `badge.oceansudo.com`）与其他站点天然隔离，而同一 `*.github.io` 主机上的不同项目可能共用授权范围。可以在浏览器的站点设置中撤销权限。

</details>
