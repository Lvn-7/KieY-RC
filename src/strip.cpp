#include "strip.h"
#include "mediatool.h"
#include <QProcess>
#include <QTimer>
#include <QtEndian>
#include <cmath>

namespace
{

bool canceled()
{
    return QThread::currentThread()->isInterruptionRequested();
}

// Work off the GUI thread. Consume small chunks, including for long recordings.
template <class Consume> bool stream(const QStringList &options, Consume consume)
{
    if (canceled())
        return false;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    QStringList args{
        "-nostdin", "-v", "error", "-threads", "1", "-filter_threads", "1", "-filter_complex_threads", "1"};
    process.start(mediaTool("ffmpeg"), args + options, QIODevice::ReadOnly);
    if (!process.waitForStarted(2000))
        return false;
    while (process.state() != QProcess::NotRunning) {
        if (canceled()) {
            process.kill();
            process.waitForFinished(1000);
            return false;
        }
        if (process.waitForReadyRead(25))
            consume(process.readAllStandardOutput());
    }
    consume(process.readAllStandardOutput());
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

QString number(double value)
{
    return QString::number(value, 'f', 6);
}

QVector<QImage> tiles(const Media &m)
{
    const int count = int(qBound(1., std::ceil(m.duration * m.fps), 12.));
    const auto size = m.size.scaled(192, 108, Qt::KeepAspectRatio);
    const int bytes = size.width() * size.height() * 4;
    if (bytes <= 0)
        return {};
    // For larger inputs seek directly to nearby keyframes instead of decoding
    // every frame of a long or high-resolution video.
    const bool sparse = m.duration > 15 || m.duration * m.fps * m.size.width() * m.size.height() > 6e8;
    const auto scale = QString("scale=%1:%2:flags=fast_bilinear").arg(size.width()).arg(size.height());
    QVector<QImage> images;
    for (int i = 0; i < (sparse ? count : 1) && !canceled(); ++i) {
        QStringList args;
        QString filter;
        if (sparse)
            args << "-ss" << number((i + 0.5) * m.duration / count) << "-noaccurate_seek";
        else
            filter = "fps=" + number(count / m.duration) + ":start_time=0:eof_action=pass,";
        args << "-i" << m.path << "-map" << "0:V:0" << "-an"
#ifdef Q_OS_WIN
             << "-fps_mode" << "passthrough"
#else
             << "-vsync" << "0"
#endif
             << "-frames:v" << QString::number(sparse ? 1 : count) << "-vf" << filter + scale << "-pix_fmt"
             << "bgra"
             << "-threads" << "1" << "-f" << "rawvideo" << "pipe:1";
        QByteArray data;
        if (!stream(args, [&](const QByteArray &chunk) { data += chunk; }))
            continue;
        for (int pos = 0; pos + bytes <= data.size(); pos += bytes) {
            QImage image(reinterpret_cast<const uchar *>(data.constData() + pos), size.width(), size.height(),
                         QImage::Format_ARGB32);
            images.append(image.copy());
        }
    }
    return images;
}

QVector<QVector<float>> waveform(const Media &m)
{
    const int tracks = qMin(2, int(m.audio.size()));
    if (!tracks)
        return {};
    // One pass for both tracks. Preserve their start offsets and pad silence.
    QString graph;
    for (int i = 0; i < tracks; ++i) {
        graph += QString("[0:a:%1]aresample=8000:async=1:first_pts=0,"
                         "aformat=channel_layouts=mono,apad[a%1];")
                     .arg(i);
    }
    graph += tracks == 1 ? "[a0]anull[pcm]" : "[a0][a1]amerge=inputs=2[pcm]";
    QStringList args{"-i", m.path,  "-filter_complex", graph, "-map", "[pcm]", "-t", number(m.duration),
                     "-f", "s16le", "pipe:1"};

    constexpr int bins = 1800;
    const double binsPerSample = bins / (m.duration * 8000.);
    QVector<QVector<float>> values(tracks, QVector<float>(bins));
    qint64 sample = 0;
    QByteArray data;
    const bool success = stream(args, [&](const QByteArray &chunk) {
        data += chunk;
        const int bytes = 2 * tracks;
        const int available = int(data.size()) / bytes * bytes;
        for (int pos = 0; pos < available; pos += bytes, ++sample) {
            const int bin = qMin(bins - 1, int(sample * binsPerSample));
            for (int i = 0; i < tracks; ++i) {
                auto &level = values[i][bin];
                const int value = qFromLittleEndian<qint16>(data.constData() + pos + 2 * i);
                level = qMax(level, std::abs(value) / 32768.f);
            }
        }
        data.remove(0, available);
    });
    return success ? values : QVector<QVector<float>>{};
}
} // namespace

Strip::Strip(const Media &media, QObject *parent) : QObject(parent)
{
    if (media.path.isEmpty() || media.size.isEmpty() || media.duration <= 0)
        return;
    // Give the preview decoder first access to the file.
    QTimer::singleShot(200, this, [this, media] {
        job = QThread::create([this, media] {
            const auto images = tiles(media);
            if (!images.isEmpty())
                QMetaObject::invokeMethod(this, [this, images] { emit thumbnails(images); });
            const auto levels = waveform(media);
            QMetaObject::invokeMethod(this, [this, levels] {
                for (int i = 0; i < levels.size(); ++i)
                    emit peaks(i, levels[i]);
            });
        });
        job->start(QThread::LowPriority);
    });
}

Strip::~Strip()
{
    if (!job)
        return;
    job->requestInterruption();
    job->wait();
    delete job;
}
