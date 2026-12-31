#include "player.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace
{
void require(bool ok, const char *message)
{
    if (!ok)
        qFatal("%s", message);
}

template <typename Predicate> void waitFor(Predicate ready)
{
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(1);
    }
    require(ready(), "Preview timed out");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    require(dir.isValid(), "No temporary directory");
    const auto path = dir.filePath("双段 预览.mkv");
    const int status =
        QProcess::execute("ffmpeg", {"-v", "error", "-nostdin", "-f", "lavfi", "-i",
                                     "color=red:s=1440x810:r=20:d=1[r];color=blue:s=1440x810:r=20:d=1[b];"
                                     "[r][b]concat=n=2:v=1:a=0",
                                     "-f", "lavfi", "-i",
                                     "anullsrc=cl=mono:r=48000:d=1[q];sine=f=440:r=48000:d=1[t];"
                                     "[q][t]concat=n=2:v=0:a=1",
                                     "-c:v", "libx264", "-preset", "ultrafast", "-c:a", "pcm_s16le", path});
    require(status == 0, "Could not make preview fixture");

    Player player;
    QColor color;
    bool red = false, blue = false;
    QObject::connect(&player, &Player::failed, [](const QString &error) { qFatal("%s", qPrintable(error)); });
    QObject::connect(&player, &Player::frame, [&](const QImage &image) {
        require(image.size() == QSize(1280, 720), "Wrong preview dimensions");
        color = image.pixelColor(10, 10);
        if (!player.playing())
            return;
        const double t = player.position();
        require((t >= 0.1 && t < 0.5) || (t >= 1.4 && t < 1.8), "Played discarded frame");
        red |= t < 0.5 && color.red() > 230;
        blue |= t >= 1.4 && color.blue() > 230;
    });
    player.load({path, {1440, 810}, 2, 20, {}});
    waitFor([&] { return color.red() > 230; });
    for (int i = 1; i <= 100; ++i)
        player.seek(i * 0.02);
    waitFor([&] { return color.blue() > 230; });
    require(player.position() == 2, "Scrub missed end of media");

    Edit edit;
    edit.spans = {{0.1, 0.5, .5}, {1.4, 1.8, 2}};
    player.setEdit(edit);
    QElapsedTimer playback;
    playback.start();
    player.play();
    waitFor([&] { return blue; });
    require(playback.elapsed() >= 750, "First clip did not play at half speed");
    waitFor([&] { return !player.playing(); });
    require(red && blue && player.position() == 1.8, "Playback did not cover retained ranges");

    player.play();
    player.pause();
    player.seek(0.2);
    waitFor([&] { return color.red() > 230; });
    require(!player.playing() && player.position() == 0.2, "Stale playback callbacks");
    player.seek(.7);
    waitFor([&] { return color.blue() > 230; });
    require(player.position() == 1.4, "Seeking a gap should land on the following clip");
    edit.spans = {{.2, 1, 2}};
    player.setEdit(edit);
    player.seek(2);
    waitFor([&] { return color.red() > 230; });
    require(player.position() == 1, "Seek past the last clip showed discarded frames");
    edit.spans.append(Span{1, 2});
    player.setEdit(edit);
    waitFor([&] { return color.blue() > 230; });
    edit.spans.removeLast();
    player.setEdit(edit);
    waitFor([&] { return color.red() > 230; });
    require(player.position() == 1, "Editing at a join moved the cursor");

#ifdef Q_OS_WIN
    if (!app.arguments().contains("--audio"))
        return 0;
    player.load({path, {1440, 810}, 2, 20, {"Audio"}});
    for (bool detached : {false, true}) {
        edit.spans = {{.1, .5, .5}};
        edit.detached = detached;
        edit.audio[0] = {{1.2, 1.8, 1, .1}};
        player.setEdit(edit);
        player.seek(.2);
        player.play();
        waitFor([&] { return !player.playing(); });
        require(player.position() == .5, "Windows audio preview stopped early");
    }
#else
    // Run the full preview graph but redirect the PulseAudio sink to PCM for inspection.
    QFile shim(dir.filePath("ffmpeg"));
    require(shim.open(QIODevice::WriteOnly), "Cannot create preview audio sink");
    shim.write(R"sh(#!/bin/bash
args=()
for arg; do
    if [[ "$arg" == "pulse" ]]; then
        if [[ -z "$TEST_PCM" ]]; then
            "$TEST_FFMPEG" "${args[@]}" null -
            exit 1
        fi
        exec "$TEST_FFMPEG" "${args[@]}" s16le -y "$TEST_PCM"
    fi
    args+=("$arg")
done
exec "$TEST_FFMPEG" "$@"
)sh");
    shim.close();
    require(shim.setPermissions(QFile::ReadOwner | QFile::ExeOwner), "Cannot enable preview audio sink");
    QFile sink(dir.filePath("preview.pcm"));
    qputenv("TEST_FFMPEG", QStandardPaths::findExecutable("ffmpeg").toLocal8Bit());
    qputenv("TEST_PCM", sink.fileName().toLocal8Bit());
    qputenv("PATH", dir.path().toLocal8Bit());
    player.load({path, {1440, 810}, 2, 20, {"声音"}});
    edit.spans = {{.1, .5, .5}};
    for (bool detached : {false, true}) {
        edit.detached = detached;
        edit.audio[0] = {{1.2, 1.8, 1, .1}};
        player.setEdit(edit);
        player.seek(.2);
        player.play();
        waitFor([&] { return !player.playing(); });
        require(sink.open(QIODevice::ReadOnly), "Missing preview audio");
        const auto data = sink.readAll();
        sink.close();
        constexpr int bytesPerSecond = 48000 * 2 * 2;
        require(data.size() == 6 * bytesPerSecond / 10, "Wrong audio duration after seeking");
        const auto window = data.mid(bytesPerSecond / 10, bytesPerSecond / 10);
        require((window != QByteArray(window.size(), 0)) == detached, "Incorrect detached audio placement");
        const auto tail = data.right(bytesPerSecond / 20);
        require(tail == QByteArray(tail.size(), 0), "Did not preserve trailing silence");
        require(sink.remove(), "Unable to reset preview sink");
    }

    // Losing the sink after frames have already arrived must not abort video.
    qunsetenv("TEST_PCM");
    player.seek(.2);
    player.play();
    waitFor([&] { return !player.playing(); });
    require(player.position() == .5, "Late audio failure stopped the video preview");
#endif
    return 0;
}
