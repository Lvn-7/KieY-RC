# KieY-RC — Lightweight Screen Recorder & Video Editor for Windows and Ubuntu Linux

[简体中文](README.md) · English

**How many apps does it take to add a 10-second demo to a PowerPoint slide?**

You record your screen, cut out the wait, and turn the clip into a GIF. Then you drop it into PowerPoint, watch the file size jump, and go looking for a compression tool.

**KieY-RC** brings all those steps into one lightweight desktop app for Windows and Ubuntu. Select a region, record your demo, and edit it once. Export a narrated **MP4** for your presentation and a looping **GIF** for your docs. You can set a target size for each file.

**Recording on Ubuntu requires X11 / Xorg.** On Wayland you can edit and export existing videos. Click **English** on the recorder to switch languages.

The [Windows 11 x64 build](#download-and-install) uses GDI for screen capture and WASAPI for system and microphone audio. It does not require X11.

## Demo

This 18-second demo shows how to record a region, cut out a section, and set a target size for a looping GIF. Recorded, edited, and exported using KieY-RC itself.

![Select a region, record the screen, cut a clip, and export a GIF in KieY-RC](docs/demo-en.gif)

## Features

- **Screen recording** — Capture a full screen, a window, or a custom region. Set the frame rate, hide the cursor, enable a countdown, or pause and resume recording.
- **Dual-track audio** — Record system audio and your microphone separately. Detach audio to move, split, or adjust the volume of individual clips.
- **Built-in video editor** — Preview frame by frame, split clips, trim the ends, or cut out a section. Set each clip’s speed from 0.5× to 2×.
- **Cropping** — Draw a custom crop or choose an aspect ratio such as 16:9, 9:16, or 1:1.
- **MP4 and GIF export** — Choose a resolution and frame rate. Mix both audio tracks into an MP4 or create a looping GIF.
- **Video and GIF compression** — Aim for a file size of 3, 5, or 10 MB. The final size depends on the duration and content.

KieY-RC is an [MIT-licensed](LICENSE) open-source desktop app built with C++17, Qt 5 or 6, and FFmpeg. The interface is available in English and Simplified Chinese.

## Screenshots

![Recorder with capture modes and audio sources on the left and recording controls on the right](docs/recorder-en.png)

![Editor with the middle clip at 1.5×, using synthetic data and audio](docs/editor-en.png)

![MP4 export with both audio tracks mixed and a 5 MB target](docs/export-en.png)

## Download and install

[![Download Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/download/v0.1.0/KieY-RC-ubuntu-22.04-amd64.deb)
[![Download Windows 11 x64 portable ZIP](docs/download-windows-x64.svg)](https://github.com/Lvn-7/KieY-RC/releases/download/v0.1.0-windows-beta.1/KieY-RC-windows-x64.zip)

**Windows** — Extract `KieY-RC-windows-x64.zip` and run `kiey-rc.exe`.

**Ubuntu** — Download the `.deb` using the Ubuntu button above or from [Releases](https://github.com/Lvn-7/KieY-RC/releases). Run this command in the download directory.

```bash
sudo apt install ./KieY-RC-ubuntu-22.04-amd64.deb
```

Launch **KieY-RC** from the applications menu or run `kiey-rc`.

## Build from source

Install the dependencies for your Ubuntu version.

```bash
# Ubuntu 22.04
sudo apt install git build-essential cmake libx11-dev qtbase5-dev libqt5svg5 ffmpeg pulseaudio-utils
```

```bash
# Ubuntu 24.04
sudo apt install git build-essential cmake libx11-dev qt6-base-dev qt6-qpa-plugins libqt6svg6 ffmpeg pulseaudio-utils
```

Clone the repository and run the build script.

```bash
git clone https://github.com/Lvn-7/KieY-RC.git
cd KieY-RC
./run.sh
```

Already have the source? Run `./run.sh` in the project directory. It rebuilds changed files and launches the app.

## Windows 11 x64

Keep the target window visible while recording.

**Build from source** — Install the toolchain and Qt 6 in an [MSYS2](https://www.msys2.org/) UCRT64 shell.

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg}
```

Install FFmpeg in PowerShell. Refresh PATH before running the build script from the project directory.

```powershell
winget install --id Gyan.FFmpeg.Shared -e
.\run.ps1
```

[MIT](LICENSE)
