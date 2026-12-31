#include "player.h"
#include "audiofilters.h"
#include "edits.h"
#include "i18n.h"
#include "mediatool.h"
#include <QElapsedTimer>
#include <QProcess>
#ifdef Q_OS_WIN
#include "windows/playback.h"
#endif

namespace
{

QString num(double n)
{
    return QString::number(n, 'f', 6);
}

// Output B,G,R,A matches QImage::Format_ARGB32 on little-endian CPUs.
// A detached track can need samples far outside the current video clip.
// Seek that input separately but keep both sinks on one FFmpeg clock.
QStringList arguments(const Media &m, const Edit &e, Span part, QSize size, double fps, bool play, Span audio,
                      const QString &sink)
{
    QStringList args{"-nostdin", "-v", "error", "-filter_threads", "1", "-filter_complex_threads", "1",
                     "-threads", "2",  "-ss",   num(part.start)};
    if (play)
        args << "-t" << num(part.end - part.start);
    args << "-i" << m.path;
    const bool audible = audio.end > audio.start;
    if (audible) {
        if (e.detached)
            args << "-ss" << num(audio.start) << "-t" << num(audio.end - audio.start) << "-vn"
                 << "-i" << m.path;
        args << "-filter_complex"
             << audiofilters::graph(m, e, e.detached ? audio.start : part.start, part.at, part.duration(),
                                    e.detached ? 1 : 0);
    }
    args << "-map" << "0:V:0";
    QString filters;
    if (play) {
        filters = QString("settb=AVTB,setpts=PTS/%1,fps=%2:start_time=0:eof_action=pass,")
                      .arg(num(part.speed), num(fps));
    } else {
        args << "-frames:v" << "1";
    }
    filters += QString("scale=%1:%2:flags=fast_bilinear").arg(size.width()).arg(size.height());
    args << "-vf" << filters << "-pix_fmt" << "bgra" << "-threads" << "1"
         << "-f" << "rawvideo" << "pipe:1";

    if (audible) {
        args << "-map" << "[sound]" << "-ac" << "2" << "-ar" << "48000"
#ifdef Q_OS_WIN
             << "-f" << "s16le" << "-flush_packets" << "1" << "-y" << sink;
#else
             << "-f" << "pulse" << "-name" << "KieY-RC" << "-buffer_duration" << "80" << sink;
#endif
    }
    return args;
}

// Keep cancellation responsive even if FFmpeg is blocked on a slow file.
template <typename Active> bool readFrame(QProcess &process, QImage &image, Active active, QString &error)
{
    QElapsedTimer idle;
    idle.start();
    auto *pixels = reinterpret_cast<char *>(image.bits());
    qint64 n = 0;
    while (active() && n < image.sizeInBytes()) {
        if (!process.bytesAvailable()) {
            if (process.state() == QProcess::NotRunning)
                return false;
            if (idle.elapsed() > 15000) {
                error = i18n::text("视频解码超时。", "Video decoding timed out.");
                return false;
            }
            process.waitForReadyRead(20);
            continue;
        }
        const auto got = process.read(pixels + n, image.sizeInBytes() - n);
        if (got <= 0)
            return false;
        n += got;
        idle.restart();
    }
    return active() && !image.isNull();
}

} // namespace

Player::Player(QObject *parent) : QObject(parent), worker(new QObject)
{
    worker->moveToThread(&decoderThread);
    connect(&decoderThread, &QThread::finished, worker, &QObject::deleteLater);
    decoderThread.start();
}

Player::~Player()
{
    stopJob();
    decoderThread.quit();
    decoderThread.wait();
}

void Player::stopJob()
{
    ++generation;
    seeking = seekAgain = false;
}

void Player::load(const Media &source)
{
    pause();
    stopJob();
    media = source;
    edit = {};
    edit.spans = {{0, media.duration}};
    seek(0);
}

void Player::setEdit(const Edit &next)
{
    // Removing or restoring the final clip can leave the cursor unchanged at
    // the join. At the end we must show the frame before it, otherwise the next one.
    const auto atEnd = [this](const Edit &e) {
        return !e.spans.isEmpty() && qFuzzyCompare(cursor, e.spans.last().end);
    };
    const bool boundaryChanged = atEnd(edit) != atEnd(next);
    edit = edits::playbackPlan(next);
    if (running || boundaryChanged)
        decode();
}

void Player::seek(double sourceSeconds)
{
    cursor = edits::toSource(edit, edits::toProject(edit, sourceSeconds));
    emit positionChanged(cursor);
    if (seeking) {
        // Complete one preview while dragging, then take only the latest request.
        seekAgain = true;
    } else {
        decode();
    }
}

void Player::play()
{
    if (running || media.path.isEmpty() || edit.spans.isEmpty())
        return;
    if (cursor >= edit.spans.last().end)
        cursor = edit.spans.first().start;
    running = true;
    emit playingChanged(true);
    decode();
}

void Player::pause()
{
    if (!running)
        return;
    stopJob();
    running = false;
    emit playingChanged(false);
}

void Player::decode()
{
    stopJob();
    if (media.path.isEmpty() || media.size.isEmpty() || media.duration <= 0 || edit.spans.isEmpty())
        return;
    const auto job = generation.load();
    seeking = !running;
    QMetaObject::invokeMethod(worker, [this, job, m = media, e = edit, play = running, start = cursor] {
        const auto active = [this, job] { return generation == job; };
        if (!active())
            return;
        const auto size = m.size.width() > 1280 || m.size.height() > 720
                              ? m.size.scaled(1280, 720, Qt::KeepAspectRatio)
                              : m.size;
        bool audio = play && !m.audio.isEmpty();
        double resume = start;
        const auto parts = edits::videoTrack(e);
        QString error;
        for (int i = 0; i < parts.size() && active(); ++i) {
            Span part = parts[i];
            if (resume >= part.end && (play || i < parts.size() - 1))
                continue;
            // At the right edge, show the last retained frame, not a deleted one.
            double seek = qMax(resume, part.start);
            if (!play)
                seek = qMin(seek, qMax(part.start, part.end - 1. / qMax(1., m.fps)));
            part.at += (seek - part.start) / part.speed;
            part.start = seek;
            const double fps = qBound(1., m.fps * part.speed, 30.);
            auto sound = audio ? audiofilters::sourceRange(m, e, part.at, part.duration()) : Span{};

            QString sink = QStringLiteral("KieY-RC");
#ifdef Q_OS_WIN
            WindowsPlayback speakers;
            if (sound.end > sound.start) {
                sink = speakers.open();
                if (sink.isEmpty()) {
                    audio = false;
                    sound = {};
                }
            }
#endif
            QProcess ffmpeg;
            ffmpeg.start(mediaTool("ffmpeg"), arguments(m, e, part, size, fps, play, sound, sink),
                         QIODevice::ReadOnly);
            if (!ffmpeg.waitForStarted(3000)) {
                error = i18n::text("无法启动 FFmpeg 预览进程。", "Could not start FFmpeg for preview.");
                break;
            }

            // Reading one frame at a time lets the OS pipe limit the decoder.
            // The GUI thread never waits for process I/O or frame timing.
            QElapsedTimer clock;
            auto waitUntil = [&](double seconds) {
                const auto target = qRound64(seconds * 1000);
                while (active()) {
                    auto elapsed = clock.elapsed();
#ifdef Q_OS_WIN
                    elapsed = speakers.elapsed(elapsed);
#endif
                    if (elapsed >= target)
                        break;
                    QThread::msleep(2);
                }
            };
            int count = 0;
            while (active()) {
                QImage image(size, QImage::Format_ARGB32);
                if (!readFrame(ffmpeg, image, active, error))
                    break;
                if (count == 0) {
                    clock.start();
#ifdef Q_OS_WIN
                    speakers.start();
#endif
                }
                const double seconds = count++ / fps;
                const double pts = part.start + seconds * part.speed;
                if (play && pts >= part.end - 1e-6)
                    continue;
                waitUntil(seconds);
                if (!active() || (play && pendingFrame.exchange(true)))
                    continue;
                QMetaObject::invokeMethod(this, [this, job, play, pts, image] {
                    if (play)
                        pendingFrame = false;
                    if (generation != job)
                        return;
                    if (play) {
                        cursor = pts;
                        emit positionChanged(pts);
                    }
                    emit frame(image);
                });
                if (!play)
                    break;
            }
            if (ffmpeg.state() != QProcess::NotRunning) {
                ffmpeg.kill();
                ffmpeg.waitForFinished(1000);
            }
            if (!active())
                return;
            if (!error.isEmpty())
                break;
            if ((ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode() != 0) && (play || !count)) {
                const auto message = QString::fromUtf8(ffmpeg.readAllStandardError()).trimmed();
                if (sound.end > sound.start) {
                    // Machines with no audio service can still preview video.
                    // FFmpeg can emit video before failing to open the audio sink.
                    const auto warning = i18n::text("音频预览不可用：%1", "Audio preview unavailable: %1");
                    qWarning("%s", qPrintable(warning.arg(message)));
                    audio = false;
                    resume = part.start + qMax(0, count - 1) * part.speed / fps;
                    --i;
                    continue;
                }
                error =
                    i18n::text("无法解码视频。\n%1", "Could not decode video.\n%1").arg(message.left(300));
                break;
            }
            if (!play)
                break;
            if (count) {
                waitUntil(part.duration());
#ifdef Q_OS_WIN
                // Preserve the last queued samples on normal EOF. A seek or
                // pause cancels this wait immediately, even if the device stalls.
                const auto deadline = qRound64(part.duration() * 1000) + 500;
                while (active() && !speakers.finished() && clock.elapsed() < deadline)
                    QThread::msleep(2);
#endif
            }
        }

        QMetaObject::invokeMethod(this, [this, job, play, error] {
            if (generation != job)
                return;
            seeking = false;
            if (play) {
                if (error.isEmpty() && !edit.spans.isEmpty()) {
                    cursor = edit.spans.last().end;
                    emit positionChanged(cursor);
                }
                pause();
            } else if (seekAgain) {
                decode();
                return;
            }
            if (!error.isEmpty())
                emit failed(error);
        });
    });
}
