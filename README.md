# KieY-RC

简体中文 · [English](README.en.md)

**为了给 PPT 加一段 10 秒的操作演示，你得打开几个软件？**

先录屏，再剪掉中间的等待时间，转成 GIF。拖进 PPT 一看，文件太大，还得再找个工具压缩。

**KieY-RC** 把这些步骤都放进了一个轻量的 Ubuntu 应用里。框选区域，录完直接剪，导出时顺手压缩。汇报用带讲解的 **MP4**，文档里放循环播放的 **GIF**，同一段演示只需剪一次。

**录屏需要 X11 / Xorg**。Wayland 下可以剪辑和导出已有视频。录制台顶部可切换中英文。

<details>
<summary>查看截图 · 录制、剪辑与导出</summary>

![录制台，左侧选择画面与音源，右侧设置录制参数](docs/recorder.png)

![剪辑台，示例将中段设为 1.5 倍速，使用模拟数据和合成音轨](docs/editor.png)

![导出窗口，选择 MP4、混合两条音轨，目标约 5 MB](docs/export.png)

</details>

## 直接下载安装

[![下载 Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-22.04-amd64.deb)

点击上方按钮或从 [Releases](https://github.com/Lvn-7/KieY-RC/releases) 下载 `.deb`，在下载目录运行以下命令。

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

[MIT](LICENSE)
