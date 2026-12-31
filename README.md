# KieY-RC — 适用于 Windows 和 Ubuntu 的轻量级录屏与视频剪辑工具

简体中文 · [English](README.en.md)

**为了给 PPT 加一段 10 秒的操作演示，你得打开几个软件？**

先录屏，再剪掉中间的等待时间，转成 GIF。拖进 PPT 一看，文件太大，还得再找个工具压缩。

**KieY-RC** 把这些步骤都放进了一个轻量的桌面应用里，Windows 和 Ubuntu 上都能用。框选区域，录完直接剪，导出时顺手压缩。汇报用带讲解的 **MP4**，文档里放循环播放的 **GIF**，同一段演示只需剪一次。

**Ubuntu 下录屏需要 X11 / Xorg**。Wayland 下可以剪辑和导出已有视频。录制台顶部可切换中英文。

[Windows 11 x64 版](#直接下载安装) 使用 GDI 录屏、WASAPI 录制系统声音和麦克风，无需 X11。

## 操作演示

这段 18 秒的动图展示了如何框选录屏、剪掉多余片段、设置目标大小并导出 GIF。演示本身也由 KieY-RC 录制、剪辑并导出。

![在 KieY-RC 中框选区域录屏、删除多余片段并导出 GIF](docs/demo.gif)

## 主要功能

- **屏幕录制**可选全屏、指定窗口或框选区域。可设置帧率、隐藏鼠标指针、开启倒计时，录制中可暂停和继续。
- **双音轨录制**将系统声音和麦克风输入保存到不同音轨。分离音频后，可单独移动、分割音频片段并调整音量。
- **视频剪辑**支持逐帧预览、分割、修剪和删除片段。每段可单独设置 0.5× 至 2× 的播放速度。
- **画面裁剪**支持自由框选，也可选用 16:9、9:16、1:1 等固定比例。
- **MP4 和 GIF 导出**可自定义分辨率和帧率。MP4 可混合两条音轨，GIF 可循环播放。
- **视频和 GIF 压缩**可将目标文件大小设为约 3、5 或 10 MB，实际大小取决于时长和画面内容。

KieY-RC 是一款支持简体中文和英文的开源桌面应用，采用 [MIT 许可证](LICENSE)。程序使用 C++17 和 Qt（5 或 6）构建界面，通过 FFmpeg 录制和处理音视频。

## 界面截图

![录制台，左侧选择画面与音源，右侧设置录制参数](docs/recorder.png)

![剪辑台，示例将中段设为 1.5 倍速，使用模拟数据和合成音轨](docs/editor.png)

![导出窗口，选择 MP4、混合两条音轨，目标约 5 MB](docs/export.png)

## 直接下载安装

[![下载 Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/download/v0.1.0/KieY-RC-ubuntu-22.04-amd64.deb)
[![下载 Windows 11 x64 便携版](docs/download-windows-x64.svg)](https://github.com/Lvn-7/KieY-RC/releases/download/v0.1.0-windows-beta.1/KieY-RC-windows-x64.zip)

**Windows**　解压 `KieY-RC-windows-x64.zip`，运行 `kiey-rc.exe`。

**Ubuntu**　点击上方 Ubuntu 按钮或从 [Releases](https://github.com/Lvn-7/KieY-RC/releases) 下载 `.deb`，在下载目录运行以下命令。

```bash
sudo apt install ./KieY-RC-ubuntu-22.04-amd64.deb
```

安装后，在应用菜单中打开 **KieY-RC**，或运行 `kiey-rc`。

## 从源码构建

先安装对应 Ubuntu 版本的依赖。

```bash
# Ubuntu 22.04
sudo apt install git build-essential cmake libx11-dev qtbase5-dev libqt5svg5 ffmpeg pulseaudio-utils
```

```bash
# Ubuntu 24.04
sudo apt install git build-essential cmake libx11-dev qt6-base-dev qt6-qpa-plugins libqt6svg6 ffmpeg pulseaudio-utils
```

首次使用时克隆仓库，运行构建脚本。

```bash
git clone https://github.com/Lvn-7/KieY-RC.git
cd KieY-RC
./run.sh
```

已有源码时，在项目目录运行 `./run.sh` 即可。脚本会重新编译改动过的文件并启动软件。

## Windows 11 x64

窗口录制时请保持目标窗口展开。

**从源码构建**　在 [MSYS2](https://www.msys2.org/) UCRT64 终端安装工具链和 Qt 6。

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg}
```

在 PowerShell 中安装 FFmpeg，刷新 PATH 后在项目目录运行构建脚本。

```powershell
winget install --id Gyan.FFmpeg.Shared -e
.\run.ps1
```

[MIT](LICENSE)
