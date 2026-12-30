# KieY-RC

简体中文 · [English](README.en.md)

**为了给 PPT 加一段 10 秒的操作演示，你得打开几个软件？**

先录屏，再剪掉中间的等待时间，转成 GIF。拖进 PPT 一看，文件太大，还得再找个工具压缩。

**KieY-RC** 把这些步骤都放进了一个轻量的 Ubuntu 应用里。框选区域，录完直接剪，导出时顺手压缩。汇报用带讲解的 **MP4**，文档里放循环播放的 **GIF**，同一段演示只需剪一次。

[![下载 Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-22.04-amd64.deb) [![下载 Ubuntu 24.04 amd64](docs/download-ubuntu-24.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-24.04-amd64.deb)

**录屏需要 X11 / Xorg**。Wayland 下可打开本地视频、剪辑和导出。

首次启动默认简体中文。点击录制台顶部的 **English** 切换到英文，点击 **简体中文** 切回。选择会自动保存。

## 安装与运行

点击上方按钮下载对应 Ubuntu 版本的 `.deb`（amd64）。[GitHub Releases](https://github.com/Lvn-7/KieY-RC/releases) 提供历史版本和 `SHA256SUMS`。在下载目录执行以下命令，APT 会自动安装运行依赖。

```bash
. /etc/os-release
sudo apt install "./KieY-RC-ubuntu-${VERSION_ID}-amd64.deb"
kiey-rc                     # 录制台
kiey-rc ./demo.mp4          # 直接剪辑
```

安装后也可以在应用菜单中搜索 **KieY-RC**。参与开发请参考[从源码构建](#从源码构建)。

## 录制

选择单屏、指定窗口或框选区域，设置 1–120 fps、鼠标指针和倒计时。系统声音与麦克风默认关闭，可分别录到两条音轨。窗口录制时需保持窗口可见、尺寸不变。

![录制台，左侧选择画面与音源，右侧设置录制参数](docs/recorder.png)

`Ctrl+Alt+R` 开始或停止，`Ctrl+Alt+P` 暂停或继续。停止后自动进入剪辑台。原片默认保存在 `~/.local/share/KieY-RC/recordings/`，格式为 MKV。

## 剪辑

点击时间轴定位，按 `Ctrl+B` 分割，选中片段按 `Delete` 删除。拖动蓝框两端调整时长。右侧的画面裁剪作用于整条视频，0.5–2 倍速只作用于选中片段。

![剪辑台，示例将中段设为 1.5 倍速，使用模拟数据和合成音轨](docs/editor.png)

- 点击轨道旁的百分比调整音量。**音频分离** 后可单独移动、剪切、变速或调整音频片段音量。导出以视频时长为准。
- `空格` 播放或暂停，`← / →` 逐帧定位，`Ctrl+滚轮` 缩放，`Ctrl+Z` 撤销，`Ctrl+Shift+Z` 重做。
- 剪辑记录仅在当前会话有效。离开前用 `Ctrl+E` 导出。

## 导出与压缩

**压缩目标** 可选关闭、3 MB、5 MB 或 10 MB。目标为近似值，实际大小取决于内容和时长。小文件不会刻意补足目标大小。

![导出窗口，选择 MP4、混合两条音轨，目标约 5 MB](docs/export.png)

| 格式 | 输出 | 启用压缩后 |
| --- | --- | --- |
| MP4 | H.264，可混合为一条 AAC 音轨 | 按成片时长分配码率，保留所选尺寸与帧率 |
| GIF | 无声，可循环 | 超出目标时等比缩小画面，保留帧率 |

## 从源码构建

C++17、Qt Widgets、Qt Concurrent、Xlib。使用系统的 FFmpeg 和 ffprobe。音频需要 PulseAudio 或 PipeWire 的 PulseAudio 兼容服务。

```bash
# Ubuntu 22.04 / Qt 5
sudo apt install git build-essential cmake libx11-dev qtbase5-dev libqt5svg5 ffmpeg pulseaudio-utils
# Ubuntu 24.04 / Qt 6，二选一
sudo apt install git build-essential cmake libx11-dev qt6-base-dev qt6-qpa-plugins libqt6svg6 ffmpeg pulseaudio-utils

git clone https://github.com/Lvn-7/KieY-RC.git
cd KieY-RC
./run.sh                    # 在用户缓存目录增量构建并启动
```

手动构建、测试和打包可用以下命令。切换 Qt 版本时用新的构建目录并指定 `-DQT_VERSION_MAJOR=5` 或 `6`。

```bash
sudo apt install xvfb xauth dpkg-dev file
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
```

[GitHub Actions](.github/workflows/ubuntu.yml) 构建并测试两个 Ubuntu 版本。推送与 `CMakeLists.txt` 版本一致的标签（如 `v0.1.0`）后，两项构建均通过才会发布安装包和校验文件。

## 许可证

[MIT](LICENSE)。Qt 与 FFmpeg 由系统提供，各自遵循原许可证。
