# KieY-RC

[简体中文](README.md) · English

**How many apps does it take to add a 10-second demo to a PowerPoint slide?**

You record your screen, cut out the wait, and turn the clip into a GIF. Then you drop it into PowerPoint, watch the file size jump, and go looking for a compression tool.

**KieY-RC** brings all those steps into one lightweight Ubuntu app. Select a region, record your demo, and edit it once. Export a narrated **MP4** for your presentation and a looping **GIF** for your docs. You can set a target size for each file.

**Recording requires X11 / Xorg.** On Wayland you can edit and export existing videos. Click **English** on the recorder to switch languages.

<details>
<summary>Screenshots · Recorder, editor and export</summary>

![Recorder with capture modes and audio sources on the left and recording controls on the right](docs/recorder-en.png)

![Editor with the middle clip at 1.5×, using synthetic data and audio](docs/editor-en.png)

![MP4 export with both audio tracks mixed and a 5 MB target](docs/export-en.png)

</details>

## Download and install

[![Download Ubuntu 22.04 amd64](docs/download-ubuntu-22.04.svg)](https://github.com/Lvn-7/KieY-RC/releases/latest/download/KieY-RC-ubuntu-22.04-amd64.deb)

Download the package above or from [Releases](https://github.com/Lvn-7/KieY-RC/releases). Run this command in the download directory.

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

[MIT](LICENSE)
