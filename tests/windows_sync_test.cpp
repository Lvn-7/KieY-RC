#include "exporter.h"
#include "player.h"
#include "recorder.h"
#include <QtEndian>
#include <QtWidgets>
#include <cmath>

static bool ffmpeg(QStringList args, QByteArray *output = nullptr)
{
    QProcess p;
    p.start("ffmpeg", QStringList{"-nostdin", "-v", "error"} + args);
    if (!p.waitForFinished(15000) || p.exitStatus() != QProcess::NormalExit || p.exitCode()) {
        qCritical() << p.errorString() << p.readAllStandardError();
        return false;
    }
    if (output)
        *output = p.readAllStandardOutput();
    return true;
}

// Record the application's own audible preview. A blue frame and a short
// reference tone share an onset in the source. Measure both in the recording.
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;
    QLabel fixture;
    fixture.setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    fixture.setScaledContents(true);
    fixture.setGeometry(80, 80, 192, 108);
    fixture.show();
    app.processEvents();
    const QString path = dir.filePath("reference.mkv");
    if (!ffmpeg({"-f", "lavfi", "-i",
                 "color=red:s=192x108:r=20:d=2,drawbox=color=blue:t=fill:enable='between(t,0.7,1.3)'", "-f",
                 "lavfi", "-i", "sine=f=997:d=0.6,adelay=700,apad=whole_dur=2", "-c:v", "ffv1", "-c:a",
                 "pcm_s16le", path}))
        return 1;
    Capture c;
    for (auto device : Recorder::sources())
        if (device.monitor && (device.preferred || c.system.isEmpty()))
            c.system = device.id;
    if (c.system.isEmpty())
        return 77;
    c.path = dir.filePath("loopback.mkv");
    c.rect = {fixture.pos() * fixture.devicePixelRatioF(), fixture.size() * fixture.devicePixelRatioF()};
    c.cursor = false;
    c.hardware = true; // exercise hardware selection and its software fallback
    c.fps = 20;
    Recorder recorder;
    Player player;
    QObject::connect(&player, &Player::frame,
                     [&](QImage image) { fixture.setPixmap(QPixmap::fromImage(image)); });
    // Return through main on failure so the temporary loopback recording is removed.
    const auto failed = [&](const QString &reason) {
        qCritical() << reason;
        app.exit(1);
    };
    QObject::connect(&player, &Player::failed, failed);
    QObject::connect(&recorder, &Recorder::failed, failed);
    const auto media = probeMedia(path);
    if (media.audio.isEmpty())
        return 1;
    player.load(media);
    QObject::connect(&recorder, &Recorder::started, [&] { QTimer::singleShot(400, &player, &Player::play); });
    QObject::connect(&player, &Player::playingChanged, [&](bool playing) {
        if (!playing)
            QTimer::singleShot(400, &recorder, &Recorder::stop);
    });
    QObject::connect(&recorder, &Recorder::finished, [&] { app.quit(); });
    QTimer::singleShot(0, [&] { recorder.start(c); });
    QTimer::singleShot(20000, [&] { app.exit(1); });
    if (app.exec())
        return 1;
    QByteArray rgb, pcm;
    if (!ffmpeg({"-i", c.path, "-vf", "fps=20:start_time=0,scale=1:1", "-f", "rawvideo", "-pix_fmt", "rgb24",
                 "-"},
                &rgb) ||
        !ffmpeg({"-i", c.path, "-vn", "-af", "aresample=8000:first_pts=0", "-ac", "1", "-f", "s16le", "-"},
                &pcm))
        return 1;
    double visual = -1, audible = -1;
    for (int i = 0; i + 2 < rgb.size(); i += 3)
        if (uchar(rgb[i + 2]) > 180 && uchar(rgb[i]) < 70) {
            visual = (i / 3) / 20.;
            break;
        }
    QVector<double> levels;
    double peak = 0;
    constexpr int chunk = 160;
    for (int start = 0; start + 2 * chunk <= pcm.size(); start += 2 * chunk) {
        double x = 0, y = 0;
        for (int j = 0; j < chunk; ++j) {
            const auto sample = qFromLittleEndian<qint16>(pcm.constData() + start + j * 2);
            const double phase = 6.28318530718 * 997 * j / 8000;
            x += sample * std::cos(phase);
            y += sample * std::sin(phase);
        }
        levels.append(std::hypot(x, y) / chunk);
        peak = qMax(peak, levels.last());
    }
    for (int i = 0; i < levels.size(); ++i)
        if (peak > 5 && levels[i] > peak * .45) {
            audible = i * .02;
            break;
        }
    qInfo() << "Reference onset (seconds), video/audio:" << visual << audible << "tone level:" << peak;
    return visual >= 0 && audible >= 0 && qAbs(visual - audible) < .20 ? 0 : 1;
}
