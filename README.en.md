# KieY-RC

[简体中文](README.md) · English

**How many apps does it take to add a 10-second demo to a PowerPoint slide?**

You record your screen, cut out the wait, and turn the clip into a GIF. Then you drop it into PowerPoint, watch the file size jump, and go looking for a compression tool.

**KieY-RC** brings all those steps into one lightweight Ubuntu app. Select a region, record your demo, and edit it once. Export a narrated **MP4** for your presentation and a looping **GIF** for your docs. You can set a target size for each file.

[![Download Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-22.04-amd64.deb) [![Download Ubuntu 24.04 amd64](docs/download-ubuntu-24.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-24.04-amd64.deb)

**Capture requires X11 / Xorg.** On Wayland, you can open, edit and export existing videos.

The app starts in Simplified Chinese. Click **English** at the top of the recorder to switch languages. Click **简体中文** to switch back. KieY-RC remembers your choice.

## Install and run

Choose the `.deb` for your Ubuntu release (amd64) above. [GitHub Releases](https://github.com/Lvn-7/KieY-RC/releases) also lists earlier versions and `SHA256SUMS`. Run these commands in the download directory. APT installs the runtime dependencies.

```bash
. /etc/os-release
sudo apt install "./KieY-RC-ubuntu-${VERSION_ID}-amd64.deb"
kiey-rc                     # Recorder
kiey-rc ./demo.mp4          # Open the editor directly
```

You can also launch **KieY-RC** from your applications menu. For development, [build from source](#build-from-source).

## Record

Choose a display, window or region. Set 1–120 fps, cursor visibility and countdown. System audio and microphone capture are off by default. Enable either or both to record separate tracks. Keep the target window visible and at a fixed size.

![Recorder with capture modes and audio sources on the left and recording controls on the right](docs/recorder-en.png)

Use `Ctrl+Alt+R` to start or stop and `Ctrl+Alt+P` to pause or resume. Stopping opens the editor. Original MKV recordings default to `~/.local/share/KieY-RC/recordings/`.

## Edit

Click the timeline to seek. Press `Ctrl+B` to split and `Delete` to remove the selected clip. Drag the blue handles to trim. In the right panel, crop applies to the whole video and speed (0.5–2×) applies to the selected clip.

![Editor with the middle clip at 1.5×, using synthetic data and audio](docs/editor-en.png)

- Click the percentage next to a track to set its volume. Select **Detach audio** to move, split, retime or adjust individual audio clips. Video length determines the export duration.
- `Space` plays or pauses, `← / →` steps through frames, and `Ctrl+scroll` zooms the timeline. Use `Ctrl+Z` to undo and `Ctrl+Shift+Z` to redo.
- Edits last for the current session. Press `Ctrl+E` to export before leaving.

## Export and compression

Set **Target size** to **Off**, 3 MB, 5 MB or 10 MB. Targets are approximate. Content and duration affect the result. Smaller files are never padded to reach a target.

![MP4 export with both audio tracks mixed and a 5 MB target](docs/export-en.png)

| Format | Output | With a target size |
| --- | --- | --- |
| MP4 | H.264 with an optional AAC mix | Budgets bitrate by edited duration and keeps the selected dimensions and frame rate |
| GIF | Silent, optional loop | Scales down oversized renders proportionally and keeps the frame rate |

## Build from source

C++17, Qt Widgets, Qt Concurrent and Xlib. KieY-RC uses the system FFmpeg and ffprobe. Audio requires PulseAudio or PipeWire's PulseAudio compatibility service.

```bash
# Choose one dependency set. Ubuntu 22.04 / Qt 5
sudo apt install git build-essential cmake libx11-dev qtbase5-dev libqt5svg5 ffmpeg pulseaudio-utils
# Ubuntu 24.04 / Qt 6
sudo apt install git build-essential cmake libx11-dev qt6-base-dev qt6-qpa-plugins libqt6svg6 ffmpeg pulseaudio-utils

git clone https://github.com/Lvn-7/KieY-RC.git
cd KieY-RC
./run.sh                    # Incremental build in the user cache, then launch
```

For manual builds, tests and packaging, run the commands below. To select a Qt version, use a fresh build directory and pass `-DQT_VERSION_MAJOR=5` or `6`.

```bash
sudo apt install xvfb xauth dpkg-dev file
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
(cd build && cpack -G DEB)
```

[GitHub Actions](.github/workflows/ubuntu.yml) builds and tests both Ubuntu versions. Pushing a tag such as `v0.1.0` publishes the two packages and their checksums after both builds pass. The tag must match the version in `CMakeLists.txt`.

## License

[MIT](LICENSE). System-provided Qt and FFmpeg retain their respective licenses.
