#include "exporter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <cmath>
#include <cstdlib>

namespace
{
void require(bool ok, const QString &message)
{
    if (!ok) {
        qCritical().noquote() << message;
        std::exit(1);
    }
}

QByteArray ffmpeg(QStringList args)
{
    QProcess p;
    p.start("ffmpeg", QStringList{"-v", "error", "-nostdin"} + args);
    const bool ok = p.waitForFinished(15000) && p.exitCode() == 0;
    require(ok, QString::fromLocal8Bit(p.readAllStandardError()));
    return p.readAllStandardOutput();
}

void checkPicture(const QString &path)
{
    // The cropped right half is red, then black (cut), then blue.
    const auto rgb =
        ffmpeg({"-i", path, "-vf", "fps=2,scale=1:1", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"});
    require(rgb.size() == 6 && uchar(rgb[0]) > 210 && uchar(rgb[5]) > 210, "Wrong crop or retained frames");
}

double tone(const QByteArray &audio, int hz)
{
    double x = 0, y = 0;
    for (int i = 0; i < audio.size() / 2; ++i) {
        const double phase = 6.28318530718 * hz * i / 8000;
        const auto sample = qFromLittleEndian<qint16>(audio.constData() + i * 2);
        x += sample * std::cos(phase);
        y += sample * std::sin(phase);
    }
    return std::hypot(x, y);
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    require(Output::validFileName("演示 01.mp4") && !Output::validFileName("../movie"), "File name check");
#ifdef Q_OS_WIN
    for (const auto &name : {"NUL.mp4", "com1.test", "LPT2", "a:b", "dir\\file", "file?", "demo."})
        require(!Output::validFileName(name), "Invalid Windows name accepted: " + QString(name));
#else
    require(Output::validFileName("a:b") && Output::validFileName("NUL.mp4"), "Linux file name rejected");
#endif
    QTemporaryDir dir;
    require(dir.isValid(), "Cannot create test directory");
    const auto source = dir.filePath("录制 素材.mkv");
    ffmpeg({"-f",
            "lavfi",
            "-i",
            "color=black:size=320x180:rate=30:d=4,"
            "drawbox=x=160:y=0:w=160:h=180:color=red:t=fill:enable='lt(t,1.5)',"
            "drawbox=x=160:y=0:w=160:h=180:color=blue:t=fill:enable='gte(t,2.5)'",
            "-f",
            "lavfi",
            "-i",
            "sine=440:d=2[lo];sine=660:d=2[hi];[lo][hi]concat=n=2:v=0:a=1",
            "-f",
            "lavfi",
            "-i",
            "sine=880:d=4",
            "-map",
            "0:v",
            "-map",
            "1:a",
            "-map",
            "2:a",
            "-c:v",
            "libx264",
            "-c:a",
            "aac",
            "-metadata:s:a:0",
            "title=系统声音",
            "-metadata:s:a:1",
            "title=麦克风",
            source});
    QString error;
    Media media = probeMedia(source, &error);
    require(error.isEmpty() && media.size == QSize(320, 180) && media.fps == 30 &&
                media.audio == QStringList{"系统声音", "麦克风"},
            "Probe failed: " + error);

    Edit edit;
    edit.spans = {{.25, 1.25, 2}, {2.75, 3.75, 2}};
    edit.crop = {160, 0, 160, 180};
    edit.volume[0] = 0;
    Output out;
    out.path = dir.filePath("结果 sample.mp4");
    out.size = {80, 90};
    out.fps = 20;
    Exporter exporter;
    QEventLoop loop;
    enum Result { None, Done, Failed, Canceled };
    Result result = None;
    int percent = -1;
    QObject::connect(&exporter, &Exporter::progress, [&](int value) {
        require(value >= percent && value <= 100, "Export progress went backwards");
        percent = value;
    });
    QObject::connect(&exporter, &Exporter::finished, [&](const QString &path) {
        require(path == out.path && percent == 100, "Bad output path or progress");
        result = Done;
        loop.quit();
    });
    QObject::connect(&exporter, &Exporter::failed, [&](const QString &message) {
        error = message;
        result = Failed;
        loop.quit();
    });
    QObject::connect(&exporter, &Exporter::canceled, [&] {
        result = Canceled;
        loop.quit();
    });
    auto run = [&](Result expected) {
        error.clear();
        result = None;
        percent = -1;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        timeout.start(15000);
        exporter.start(media, edit, out);
        if (expected == Canceled)
            exporter.cancel();
        if (result == None)
            loop.exec();
        require(result == expected && !exporter.busy(), "Unexpected export result: " + error);
    };

    const auto target = out.path;
    out.path = source;
    run(Failed);
    require(probeMedia(source).size == media.size, "Original video was overwritten");
    out.path = target;
    run(Done);
    const auto mp4 = probeMedia(out.path, &error);
    require(mp4.size == out.size && mp4.fps == 20 && mp4.audio.size() == 1 &&
                std::abs(mp4.duration - 1.) < .08,
            "Unexpected MP4 metadata: " + error);
    checkPicture(out.path);
    auto pcm = ffmpeg({"-i", out.path, "-vn", "-ac", "1", "-ar", "8000", "-f", "s16le", "-"});
    require(tone(pcm, 880) > 10 * tone(pcm, 440), "Independent gain or pitch failed");

    out.gif = true;
    out.path = dir.filePath("结果.gif");
    out.size = {81, 91};
    out.fps = 10;
    out.colors = 64;
    out.loop = false;
    run(Done);
    const auto gif = probeMedia(out.path, &error);
    require(gif.size == out.size && gif.audio.isEmpty() && std::abs(gif.duration - 1.) < .11,
            "Unexpected GIF metadata: " + error);
    checkPicture(out.path);
    const auto previousSize = QFileInfo(out.path).size();
    out.colors = 1;
    run(Failed);
    require(QFileInfo(out.path).size() == previousSize, "Failed render replaced old output");
    out.colors = 256;
    run(Canceled);
    require(QFileInfo(out.path).size() == previousSize, "Cancel replaced old output");

    out.gif = false;
    out.size = mp4.size;
    // Source audio changes from 440 to 660 Hz at 2 s. Red lasts 0.5 s,
    // blue lasts 2 s. A global speed or misplaced audio cut fails this test.
    edit.spans = {{.25, 1.25, 2}, {2.75, 3.75, .5}};
    edit.volume[0] = 1;
    edit.volume[1] = 0;
    out.path = dir.filePath("mixed-speed.mp4");
    out.fps = 20;
    auto audio = [&] {
        return ffmpeg({"-i", out.path, "-vn", "-ac", "1", "-ar", "8000", "-f", "s16le", "-"});
    };
    auto level = [&](double time, int hz) { return tone(pcm.mid(qRound(time * 8000) * 2, 1600), hz); };
    auto mixedPicture = [&] {
        const auto rgb =
            ffmpeg({"-i", out.path, "-vf", "fps=2,scale=1:1", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"});
        require(rgb.size() == 15 && uchar(rgb[0]) > 210 && uchar(rgb[5]) > 210 && uchar(rgb[14]) > 210,
                "Incorrect segment duration in mixed-speed video");
    };
    run(Done);
    mixedPicture();
    pcm = audio();
    require(level(.15, 440) > 100000 && level(.65, 660) > 100000 && level(2.2, 660) > 100000,
            "Linked audio did not follow the video cuts and speeds");
    out.gif = true;
    out.path = dir.filePath("mixed-speed.gif");
    run(Done);
    mixedPicture();

    // Keep only blue video, using audio from both outside and inside that range.
    // Track 0 stays quiet at first, then plays quietly at 2x and normally at 1x.
    // Track 1 overlaps its second clip and plays beyond the end of the picture.
    out.gif = false;
    out.path = dir.filePath("detached.mp4");
    edit.spans = {{2.5, 3.75, .5}};
    edit.volume[1] = 1;
    edit.detached = true;
    edit.audio[0] = {{0, 1, 2, .25, .25}, {2.5, 3.5, 1, 1}, {0, 1, 1, 2, 0}};
    edit.audio[1] = {{0, 1, .5, 1.5}};
    run(Done);
    pcm = audio();
    require(std::abs(pcm.size() / 16000. - 2.5) < .05 && level(.08, 440) < 5000 && level(.85, 440) < 5000,
            "Detached audio gaps or output length failed");
    require(level(.4, 440) > 100000 && level(1.1, 660) > 3 * level(.4, 440) && level(1.7, 880) > 100000 &&
                level(1.7, 660) > 100000 && level(2.2, 440) < 5000 && level(2.2, 880) > 100000,
            "Detached clip timing, speed, gain or independent track mix failed");
    edit.volume[0] = edit.volume[1] = 0;
    run(Done);
    pcm = audio();
    require(std::abs(pcm.size() / 16000. - 2.5) < .05 && tone(pcm, 440) == 0 && tone(pcm, 880) == 0,
            "Muted audio must not leak into the export");
    edit.audio[0].clear();
    edit.audio[1].clear();
    run(Done);
    require(probeMedia(out.path).audio.isEmpty(), "Deleted audio returned in MP4");
    edit.spans.first().speed = 0;
    run(Failed);
    edit.spans.first().speed = 1;

    out.path = media.path;
    run(Failed);
    media = mp4;
    edit = Edit{};
    edit.spans = {{0, media.duration, .5}};
    out.path = dir.filePath("reuse.mp4");
    run(Done);
    auto slow = probeMedia(out.path, &error);
    require(slow.audio.size() == 1 && std::abs(slow.duration - 2.) < .12, "Slow playback failed");
    out.audio = false;
    run(Done);
    media = probeMedia(out.path, &error);
    require(media.audio.isEmpty() && error.isEmpty(), "Expected silent MP4");
    out.path = dir.filePath("trimmed.mp4");
    out.audio = true;
    edit.spans = {{1.1, 1.9}};
    run(Done);
    const auto trimmed = probeMedia(out.path, &error);
    require(trimmed.audio.isEmpty() && std::abs(trimmed.duration - .8) < .01,
            "Trim from a silent source failed");
    // An entropy-rich source forces both encoders to exercise the 3 MB budget.
    const auto moving = dir.filePath("motion.mkv");
    ffmpeg({"-f", "lavfi", "-i", "color=gray:s=480x270:r=24:d=3,noise=c0s=96:c0f=t+u",
            "-f", "lavfi", "-i", "sine=440:d=3", "-c:v", "ffv1", "-c:a", "pcm_s16le", moving});
    media = probeMedia(moving, &error);
    require(media.size == QSize(480, 270), "Compression source failed");
    edit = {};
    edit.spans = {{0, media.duration}};
    out.size = media.size;
    out.fps = 24;
    out.crf = 18;
    for (bool gifFormat : {false, true}) {
        out.gif = gifFormat;
        out.path = dir.filePath(out.gif ? "budget.gif" : "budget.mp4");
        out.targetMB = 0;
        run(Done);
        const auto original = QFileInfo(out.path).size();
        out.targetMB = 3;
        run(Done);
        const auto compressed = QFileInfo(out.path).size();
        const auto result = probeMedia(out.path, &error);
        require(compressed < original && compressed < 3600000 && !result.path.isEmpty() &&
                    std::abs(result.duration - media.duration) < .12, "Size budget or duration failed");
        if (out.gif)
            require(result.audio.isEmpty() && result.size.width() < media.size.width() &&
                        std::abs(result.size.width() / double(result.size.height()) - 16. / 9) < .04,
                    "GIF retry did not preserve aspect");
        else
            require(result.audio.size() == 1 && result.size == media.size && result.fps == out.fps,
                    "Compressed MP4 lost audio, dimensions or frame rate");
        run(Canceled);
        require(QFileInfo(out.path).size() == compressed, "Cancel replaced compressed output");
    }
    require(QDir(dir.path()).entryList({".kiey-*"}, QDir::Files | QDir::Hidden).isEmpty(),
            "Temporary output was not cleaned up");
    return 0;
}
