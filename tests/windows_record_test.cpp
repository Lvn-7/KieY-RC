#include "desktop.h"
#include "exporter.h"
#include "recorder.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QWidget fixture(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    fixture.setWindowTitle("KieY capture test");
    fixture.setStyleSheet("background:#e02e28");
    fixture.setGeometry(60, 60, 320, 180);
    fixture.show();
    app.processEvents();
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    const bool full = app.arguments().contains("--fullscreen");
    const bool extended = app.arguments().contains("--long");
    const auto devices = Recorder::sources();
    Capture c;
    for (const auto &device : devices) {
        auto &id = device.monitor ? c.system : c.mic;
        if (id.isEmpty() || device.preferred)
            id = device.id;
    }
    if (!full && (c.system.isEmpty() || c.mic.isEmpty())) {
        qWarning("Real endpoint test requires both an output and a microphone");
        return 77;
    }
    const qreal scale = fixture.devicePixelRatioF();
    c.rect = QRect(fixture.pos() * scale, fixture.size() * scale);
    c.window = fixture.winId();
    c.path = dir.filePath(QStringLiteral("双轨 recording.mkv"));
    c.hardware = false;
    c.fps = 20;
    if (full) {
        c.rect = Desktop::pixels(app.primaryScreen());
        c.window = 0;
        c.mic.clear();
        c.system.clear();
        c.hardware = true;
        c.fps = 12;
    }
    Recorder recorder;
    if (!full) {
        bool canceled = false;
        const auto connection = QObject::connect(&recorder, &Recorder::canceled, [&] { canceled = true; });
        recorder.start(c);
        recorder.stop(); // The audio workers have not notified the event loop yet.
        QObject::disconnect(connection);
        if (!canceled || recorder.busy() || QFileInfo::exists(c.path))
            return 1;
    }
    QString events;
    QObject::connect(&recorder, &Recorder::started, [&] {
        events += "S";
        if (full)
            QTimer::singleShot(500, &recorder, &Recorder::stop);
        else
            QTimer::singleShot(extended ? 30000 : 1100, &recorder, &Recorder::pause);
    });
    QObject::connect(&recorder, &Recorder::paused, [&] {
        events += "P";
        fixture.setStyleSheet("background:#2460e0");
        QTimer::singleShot(250, &recorder, &Recorder::resume);
    });
    QObject::connect(&recorder, &Recorder::resumed, [&] {
        events += "R";
        QTimer::singleShot(1100, &recorder, &Recorder::stop);
    });
    QObject::connect(&recorder, &Recorder::failed, [&](QString reason) {
        qCritical() << reason;
        app.exit(1);
    });
    QObject::connect(&recorder, &Recorder::finished, [&] {
        events += "F";
        app.quit();
    });
    QTimer::singleShot(0, [&] { recorder.start(c); });
    QTimer::singleShot(extended ? 75000 : 40000, [&] { app.exit(1); });
    if (app.exec() || events != (full ? "SF" : "SPRF"))
        return 1;
    auto media = probeMedia(c.path);
    qInfo() << "Recorded:" << media.size << media.fps << media.duration << media.audio;
    // The encoder pads odd capture dimensions for yuv420p.
    const QSize padded((c.rect.width() + 1) & ~1, (c.rect.height() + 1) & ~1);
    if (full)
        return media.size == padded && media.audio.isEmpty() && media.fps == c.fps ? 0 : 1;
    if (media.size != padded || media.fps != c.fps || media.audio.size() != 2 ||
        media.duration < (extended ? 30 : 2) || media.duration > (extended ? 39 : 8))
        return 1;
    QProcess probe;
    probe.start("ffprobe", {"-v", "error", "-show_packets", "-show_entries", "packet=stream_index,pts_time",
                            "-of", "json", c.path});
    if (!probe.waitForFinished(5000) || probe.exitCode())
        return 1;
    double first[3] = {-1, -1, -1}, last[3]{};
    for (auto v : QJsonDocument::fromJson(probe.readAllStandardOutput()).object()["packets"].toArray()) {
        auto packet = v.toObject();
        const int i = packet["stream_index"].toInt();
        if (i < 0 || i >= 3)
            return 1;
        const double pts = packet["pts_time"].toString().toDouble();
        if (first[i] < 0)
            first[i] = pts;
        last[i] = pts;
    }
    if (first[0] < 0)
        return 1;
    for (int i : {1, 2}) {
        qInfo() << "Stream" << i << "start/end offset" << first[i] - first[0] << last[i] - last[0];
        if (first[i] < 0 || qAbs(first[i] - first[0]) > .35 || qAbs(last[i] - last[0]) > .35)
            return 1;
    }
    QProcess colors;
    colors.start("ffmpeg", {"-v", "error", "-i", c.path, "-an", "-vf", "fps=2,scale=1:1", "-f", "rawvideo",
                            "-pix_fmt", "rgb24", "-"});
    if (!colors.waitForFinished(5000) || colors.exitCode())
        return 1;
    const auto rgb = colors.readAllStandardOutput();
    return rgb.size() >= 6 && uchar(rgb[0]) > 150 && uchar(rgb.back()) > 150 ? 0 : 1;
}
