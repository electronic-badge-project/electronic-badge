[![Picture Badge · USB 图片徽章，银色圆屏里是一幅海上日落](docs/assets/readme/cover.svg)](https://electronic-badge-project.github.io/electronic-badge/)

<div align="center">

**[百闻不如一见，在线试玩 ↗](https://electronic-badge-project.github.io/electronic-badge/#try-live)**　 ·　 [连接我的徽章](https://electronic-badge-project.github.io/electronic-badge/console/)　 ·　 [固件下载](https://github.com/electronic-badge-project/electronic-badge/releases)　 ·　 [English](readme_en.md)

</div>

# 一枚可以换图的徽章

今天戴喜欢的角色，明天换成自己拍的晚霞。Picture Badge 把一块 **Waveshare ESP32-S3-Touch-AMOLED-1.75C** 圆屏开发板变成图片徽章：在浏览器里裁好图，用 USB 传过去，接上电池就能带走。照片存在徽章里，关掉网页也能继续播放。

如果朋友也做了一枚，试试**同好雷达**。各自选好常玩的游戏，两枚徽章靠近时，遇到相同的选择，圆屏边缘就会亮起一圈光。两枚徽章直接用蓝牙相认，带去展会也不用找 Wi-Fi。

## 先玩玩看

[在网页里转动徽章、试试菜单 →](https://electronic-badge-project.github.io/electronic-badge/#try-live) 手边没有开发板也能玩。下面是徽章菜单的画面记录。

<p align="center">
  <img src="docs/assets/readme/playback.png" width="30%" alt="播放菜单，可开关轮播、调整间隔和切换图片">
  <img src="docs/assets/readme/animation.png" width="30%" alt="动画菜单，可选择换图效果和画面转动方式">
  <img src="docs/assets/readme/display.png" width="30%" alt="显示菜单，可调整屏幕亮度">
</p>

- **翻相册。** 把一组图按顺序或随机轮播。换图可以渐暗再亮、从右边滑入，或像水波一样从圆心展开。停在同一张时，也可以让它慢慢转，大约 24 秒一圈。
- **认同好。** 除了选游戏，你们还可以约一个只有彼此知道的暗号。提示音默认关闭，想凭声音认出同好，可以给不同游戏配上不同的声音。
- **收进口袋。** 只想带图出门，就照常播放。想在息屏后继续找同好，可以打开雷达和息屏待机。

## 把第一张图传上去

**已经装好固件？** 准备一根能传数据的 USB 线就可以开始。**刚拿到空白开发板？** 先看[首次安装](docs/firmware-guide.md#first-install)。

1. **连接。** 用数据线接上徽章，在电脑的 Chrome 或 Edge 打开[网页控制台](https://electronic-badge-project.github.io/electronic-badge/console/)，点「连接徽章」，选中对应设备。Android Chrome 也可以通过 USB 传图。
2. **裁图。** 拖入、粘贴或选取一张 JPG、PNG 或 WebP，调整大小和位置。圆框里留下的，就是徽章上会看到的。裁切和编码都在本机完成。
3. **上传。** 保留「自动选择空槽位」，点「上传到徽章」。等网页读回图片、确认校验通过，再点「断开」。想轮播就多传几张，在播放菜单里设好间隔。

[![网页控制台的离线裁图示例，可看到原图和圆形预览](docs/assets/console-desktop.webp)](https://electronic-badge-project.github.io/electronic-badge/console/)

*控制台裁图示例，截图时未连接设备。[查看手机尺寸的界面](docs/assets/console-mobile.webp)*

## 安装与开发

| 你手上的是什么？ | 从这里开始 |
| --- | --- |
| 一块确认空白的新板 | [首次安装固件和空图库](docs/firmware-guide.md#first-install) |
| 已经存了图片的徽章 | [保留图库，更新应用固件](docs/firmware-guide.md#firmware-update) |
| 一份刚克隆的源码 | [准备依赖、构建和运行测试](docs/firmware-guide.md#从源码构建) |

**升级已有设备时只写 APP。** 完整初始化里的 `uploadfs` 会覆盖图库。如果还在用 v1，请先在旧固件下导出并核验照片，再升级到 v2。

固件在 [src/](src/)，网页控制台在 [docs/console/](docs/console/)，两端直接通过 USB 通信。介绍页、试玩模型和控制台都从 [docs/](docs/) 部署，开发时可以在本机预览。

## 常见问题

<details>
<summary><b>网页能裁图，但找不到徽章？</b></summary>

裁图不需要连接设备。先确认线材能传文件，再关闭占用串口的工具或其他标签页，重新点「连接徽章」。用托管的 HTTPS 页面，或从 localhost 打开本地预览。Linux 上还需确认当前用户有串口权限。

</details>

<details>
<summary><b>图片已经保存，为什么屏幕还是上一张？</b></summary>

写入图库和切换屏幕是两个步骤。如果控制台提示「图片已保存」，先点槽位读回预览，确认后再点「显示此槽位」即可重试切换。

</details>

<details>
<summary><b>熄屏后怎么唤醒？</b></summary>

接着 USB 时，默认闲置 15 秒熄屏，网页仍能操作设备。用电池且未开启雷达待机时，手动熄屏会关机；长按 POWER 约 2 秒重新开机。电池自动关机默认关闭，可以单独设置超时。雷达待机遇到电量 15% 或以下会优先关机，实际待机时长尚未测量。

</details>

<details>
<summary><b>为什么我的徽章没有雷达或音效？</b></summary>

连接后看控制台设备信息里的「固件能力」。旧固件可能只支持部分功能。需要升级时，从[更新指南](docs/firmware-guide.md#firmware-update)开始；浏览器刷写使用支持 Web Serial 的桌面浏览器。

</details>
