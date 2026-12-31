#include "recorder.h"
#include "i18n.h"
#include "mediatool.h"
#ifdef Q_OS_WIN
#include "windows/capture.h"
#endif

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
#ifndef Q_OS_WIN
QJsonDocument pactl(const QStringList &args)
{
    QProcess command;
    command.start("pactl", QStringList{"-f", "json"} + args);
    if (!command.waitForFinished(700)) {
        command.kill();
        command.waitForFinished();
        return {};
    }
    return QJsonDocument::fromJson(command.readAllStandardOutput());
}
#endif

QStringList labels(const Capture &c)
{
    QStringList args;
    if (!c.system.isEmpty())
        args << "-metadata:s:a:0" << "title=" + i18n::text("系统声音", "System audio");
    if (!c.mic.isEmpty())
        args << (c.system.isEmpty() ? "-metadata:s:a:0" : "-metadata:s:a:1")
             << "title=" + i18n::text("麦克风", "Microphone");
    return args;
}
} // namespace

#ifndef Q_OS_WIN
QVector<AudioSource> Recorder::sources()
{
    const auto devices = pactl({"list", "sources"}).array();
    if (devices.isEmpty())
        return {};
    const auto defaults = pactl({"info"}).object();
    const QString sink = defaults["default_sink_name"].toString();
    const QString mic = defaults["default_source_name"].toString();
    QVector<AudioSource> result;
    for (const auto &entry : devices) {
        const auto device = entry.toObject();
        const QString id = device["name"].toString();
        if (id.isEmpty())
            continue;
        const QString output = device["monitor_source"].toString();
        const bool monitor = !output.isEmpty() || id.endsWith(".monitor");
        const bool primary =
            monitor ? (!sink.isEmpty() && (id == sink + ".monitor" || output == sink)) : id == mic;
        // PulseAudio 15 replaces some non-ASCII descriptions with "(null)".
        const QString description = device["description"].toString();
        const QString name = description.isEmpty() || description == "(null)" ? id : description;
        result.append({id, name, monitor, primary});
    }
    return result;
}
#endif

Recorder::Recorder(QObject *parent) : QObject(parent)
{
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, &process, &QProcess::kill);
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] {
        // FFmpeg's first progress report confirms that the encoder actually opened.
        while (process.canReadLine()) {
            const QByteArray line = process.readLine();
            if (hasFrames || !line.startsWith("frame=") || line.mid(6).trimmed().toInt() <= 0)
                continue;
            hasFrames = true;
            if (state == Stopping) {
                endSegment();
            } else if (state == Capturing) {
                deadline.stop();
                if (segments)
                    emit resumed();
                else
                    emit started();
            }
        }
    });
    connect(&process, &QProcess::readyReadStandardError, this,
            [this] { errors = (errors + process.readAllStandardError()).right(4096); });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(i18n::text("无法启动 FFmpeg，请安装 ffmpeg 并检查 PATH。",
                            "Could not start FFmpeg. Install ffmpeg and check your PATH."));
    });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &Recorder::onExit);
}

Recorder::~Recorder()
{
    disconnect(&process, nullptr, this, nullptr);
    if (process.state() != QProcess::NotRunning) {
        process.write("q\n");
        if (!process.waitForFinished(1500)) {
            process.kill();
            process.waitForFinished();
        }
    }
    if (directory && (hasFrames || segments))
        directory->setAutoRemove(false);
}

void Recorder::start(const Capture &options)
{
    if (busy())
        return;
    if (!options.rect.isValid() || options.fps < 1 || options.fps > 120) {
        emit failed(i18n::text("录制区域或帧率无效。", "Invalid recording area or frame rate."));
        return;
    }
#ifndef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("DISPLAY") || qEnvironmentVariable("XDG_SESSION_TYPE") == "wayland") {
        emit failed(i18n::text("当前版本仅支持 X11。请登录 Ubuntu on Xorg 后再录制。",
                               "Recording requires X11. Sign in to Ubuntu on Xorg to record."));
        return;
    }
#endif
    const QFileInfo file(options.path);
    if (options.path.isEmpty() || file.exists() || !QDir().mkpath(file.absolutePath())) {
        emit failed(i18n::text("录制路径无效或文件已存在。请选择新的文件名。",
                               "Invalid recording path or file already exists. Choose a new filename."));
        return;
    }
    segments = 0;
    hasFrames = false;
    directory = std::make_unique<QTemporaryDir>(file.absolutePath() + "/kiey-XXXXXX");
    if (!directory->isValid()) {
        fail(i18n::text("无法创建录制目录，请检查磁盘空间和写入权限。",
                        "Could not create the recording folder. Check disk space and write permissions."));
        return;
    }
    capture = options;
#ifdef Q_OS_WIN
    // Do not open the desktop and audio devices twice on non-NVIDIA systems.
    capture.hardware &= QFileInfo::exists(qEnvironmentVariable("SystemRoot") + "/System32/nvEncodeAPI64.dll");
#else
    capture.hardware &= QFileInfo::exists("/dev/nvidiactl");
#endif
    recordSegment();
}

void Recorder::recordSegment()
{
    errors.clear();
    hasFrames = false;
#ifdef Q_OS_WIN
    state = Preparing;
    captureError.clear();
    winAudio = std::make_unique<WindowsCapture>();
    winAudio->prepare(capture, [this] { startEncoder(); }, [this](QString reason) {
        if (!captureError.isEmpty())
            return;
        if (state == Preparing) {
            fail(reason);
            return;
        }
        // Flush the current MKV, but report a device failure even if FFmpeg exits cleanly.
        captureError = reason;
        state = Stopping;
        endSegment();
    });
#else
    startEncoder();
#endif
}

void Recorder::startEncoder()
{
    state = Capturing;
    const QString fps = QString::number(capture.fps);
#ifdef Q_OS_WIN
    QStringList args;
    int tracks = 0;
    QString videoFilter;
    const QString problem = winAudio->inputs(capture, args, tracks, videoFilter);
    if (!problem.isEmpty()) {
        fail(problem);
        return;
    }
    if (tracks)
        args << "-af" << "aresample=48000" << "-c:a" << "aac" << "-b:a" << "160k" << labels(capture);
    args << "-vf" << videoFilter << "-r" << fps << "-fps_mode" << "cfr";
#else
    const QRect r = capture.rect;
    const QString size = QString("%1x%2").arg(r.width()).arg(r.height());
    QString display = qEnvironmentVariable("DISPLAY");

    // X11 and Pulse supply wall-clock timestamps. Keep their actual offsets, then
    // subtract the same epoch from all streams and correct audio drift gradually.
    const QString origin = QString::number(QDateTime::currentMSecsSinceEpoch()) + "/1000/TB";
    QStringList args{"-hide_banner",
                     "-loglevel",
                     "error",
                     "-nostats",
                     "-progress",
                     "pipe:1",
                     "-copyts",
                     "-n",
                     "-thread_queue_size",
                     "4",
                     "-probesize",
                     "32",
                     "-f",
                     "x11grab",
                     "-framerate",
                     fps,
                     "-video_size",
                     size,
                     "-draw_mouse",
                     capture.cursor ? "1" : "0"};
    if (capture.window)
        args << "-window_id" << QString::number(capture.window);
    else
        display += QString("+%1,%2").arg(r.x()).arg(r.y());
    args << "-i" << display;

    int tracks = 0;
    for (const QString &id : {capture.system, capture.mic}) {
        if (id.isEmpty())
            continue;
        // Pulse already describes the PCM format. Probing here would block startup
        // on each inactive monitor before any video packet could be processed.
        args << "-thread_queue_size" << "128" << "-nofind_stream_info"
             << "-f" << "pulse" << "-name" << "KieY-RC" << "-sample_rate" << "48000"
             << "-fragment_size" << "3840" << "-i" << id;
        ++tracks;
    }
    args << "-map" << "0:v";
    for (int i = 1; i <= tracks; ++i)
        args << "-map" << QString("%1:a").arg(i);
    if (tracks)
        args << "-af" << "asetpts=PTS-" + origin + ",aresample=async=1000:first_pts=0" << "-c:a" << "aac"
             << "-b:a" << "160k" << labels(capture);

    args << "-vf" << "setpts=PTS-" + origin + ",pad=ceil(iw/2)*2:ceil(ih/2)*2" << "-r" << fps << "-vsync"
         << "1";
#endif
    args << "-g" << fps << "-bf" << "0" << "-pix_fmt" << "yuv420p";
    if (capture.hardware)
        args << "-c:v" << "h264_nvenc" << "-preset" << "p4" << "-tune" << "ll" << "-delay" << "0" << "-rc"
             << "constqp" << "-qp" << "18";
    else
        args << "-c:v" << "libx264" << "-preset" << "veryfast" << "-tune" << "zerolatency" << "-crf" << "18";

    args << directory->filePath(QString::number(segments) + ".mkv");
    deadline.start(12000);
    process.start(mediaTool("ffmpeg"), args);
}

void Recorder::pause()
{
    if (state == Capturing && hasFrames) {
        state = Pausing;
        endSegment();
    }
}

void Recorder::resume()
{
    if (state == Paused)
        recordSegment();
}

void Recorder::stop()
{
#ifdef Q_OS_WIN
    if (state == Preparing) {
        // A stop during device initialization must not start a delayed recording.
        winAudio.reset();
        if (segments) {
            combine();
        } else {
            directory.reset();
            state = Idle;
            emit canceled();
        }
        return;
    }
#endif
    if (state == Paused) {
        combine();
    } else if (state == Pausing) {
        state = Stopping;
    } else if (state == Capturing) {
        state = Stopping;
        // Keep a short clip even when stop arrives before the encoder is ready.
        if (hasFrames)
            endSegment();
    }
}

void Recorder::endSegment()
{
    process.write("q\n");
    deadline.start(6000);
}

void Recorder::onExit(int code, QProcess::ExitStatus status)
{
    deadline.stop();
#ifdef Q_OS_WIN
    winAudio.reset();
    if (!captureError.isEmpty()) {
        fail(captureError);
        return;
    }
#endif
    if (code != 0 || status != QProcess::NormalExit) {
        if (capture.hardware && !hasFrames && !segments && state == Capturing &&
            errors.toLower().contains("nvenc")) {
            capture.hardware = false;
            QFile::remove(directory->filePath("0.mkv"));
            recordSegment();
            return;
        }
        const QString reason = state == Joining
            ? i18n::text("无法合并录制片段。", "Could not merge the recorded clips.")
            : i18n::text("录制失败，请检查选区、音频设备和磁盘空间。",
                         "Recording failed. Check the selected area, audio devices and disk space.");
        fail(reason + "\n" + QString::fromUtf8(errors).trimmed().right(500));
        return;
    }
    if (state == Joining) {
        publish("joined.mkv");
        return;
    }
    if (hasFrames)
        ++segments;
    if (!segments) {
        fail(i18n::text("未录到画面，请稍后重试。", "No frames captured. Please try again."));
    } else if (state == Pausing) {
        state = Paused;
        emit paused();
    } else {
        combine();
    }
}

void Recorder::combine()
{
    if (segments == 1) {
        publish("0.mkv");
        return;
    }
    // The concat manifest references only relative, internally generated names.
    // Stream copy avoids a full re-encode after a pause.
    state = Joining;
    QFile list(directory->filePath("parts.txt"));
    QByteArray manifest;
    for (int i = 0; i < segments; ++i)
        manifest += "file " + QByteArray::number(i) + ".mkv\n";
    if (!list.open(QIODevice::WriteOnly) || list.write(manifest) != manifest.size() || !list.flush()) {
        fail(i18n::text("无法保存片段列表，请检查磁盘空间。",
                        "Could not save the clip list. Check disk space."));
        return;
    }
    list.close();
    errors.clear();
    QStringList args{"-hide_banner", "-loglevel",     "error", "-n", "-f", "concat",
                     "-i",           list.fileName(), "-map",  "0",  "-c", "copy"};
    args << labels(capture) << directory->filePath("joined.mkv");
    process.start(mediaTool("ffmpeg"), args);
}

void Recorder::publish(const QString &file)
{
    if (!QFile::rename(directory->filePath(file), capture.path)) {
        fail(i18n::text("无法保存录制文件，请检查目标路径。",
                        "Could not save the recording. Check the destination path."));
        return;
    }
    QFile::setPermissions(capture.path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    state = Idle;
    directory.reset();
    emit finished(capture.path);
}

void Recorder::fail(QString reason)
{
    deadline.stop();
    state = Idle;
#ifdef Q_OS_WIN
    winAudio.reset();
#endif
    // FFmpeg may have written a short clip before its first progress report.
    if (directory && directory->isValid() &&
        (hasFrames || segments || QFileInfo(directory->filePath("0.mkv")).size() > 0)) {
        directory->setAutoRemove(false);
        reason += i18n::text("\n已保留录制片段：", "\nRecorded clips saved in ") + directory->path();
    }
    directory.reset();
    emit failed(reason);
}
