#include "exporter.h"
#include "audiofilters.h"
#include "i18n.h"
#include "mediatool.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cstdio>
#ifdef Q_OS_WIN
#include <QRegularExpression>
#include <qt_windows.h>
#include <filesystem>
#else
#include <sys/stat.h>
#endif

namespace
{
double rate(const QString &text)
{
    const double top = text.section('/', 0, 0).toDouble();
    const double bottom = text.section('/', 1, 1).toDouble();
    return bottom > 0 ? top / bottom : 0;
}

bool sameFile(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
    std::error_code error;
    const bool equal = std::filesystem::equivalent(a.toStdWString(), b.toStdWString(), error);
    return error ? QFileInfo(a) == QFileInfo(b) : equal;
#else
    struct stat s{}, t{};
    return ::stat(QFile::encodeName(a), &s) == 0 && ::stat(QFile::encodeName(b), &t) == 0 &&
           s.st_dev == t.st_dev && s.st_ino == t.st_ino;
#endif
}

QString decimal(double value)
{
    return QString::number(value, 'f', 6);
}

bool validClip(const Span &part, double duration)
{
    return part.start >= 0 && part.end > part.start && part.end <= duration + .001 && part.speed >= .5 &&
           part.speed <= 2;
}

QString videoGraph(const Media &m, const Edit &edit, const Output &out, double offset)
{
    QStringList sources, segments, filters;
    double elapsed = 0;
    qint64 frames = 0;
    for (const auto &s : edit.spans) {
        // Round the cumulative timestamp, not each clip's duration. At low GIF
        // rates individual clips can be shorter than a single output frame.
        elapsed += s.duration();
        const auto end = qMax(1LL, qRound64(elapsed * out.fps));
        if (end == frames)
            continue;
        const auto index = segments.size();
        sources << QString("[v%1]").arg(index);
        segments << QString("[c%1]").arg(index);
        const auto part = QString("trim=start=%1:end=%2,tpad=stop_mode=clone:stop=2,"
                                  "settb=AVTB,setpts=(PTS-STARTPTS)/%3,"
                                  "fps=%4:start_time=0:eof_action=pass,trim=end_frame=%5")
                              .arg(decimal(s.start - offset), decimal(s.end - offset), decimal(s.speed))
                              .arg(out.fps)
                              .arg(end - frames);
        filters << sources.last() + part + segments.last();
        frames = end;
    }
    filters.prepend(QString("[0:V:0]split=%1").arg(sources.size()) + sources.join(""));
    const QRect crop = edit.crop.isEmpty() ? QRect(QPoint(), m.size) : edit.crop;
    filters << segments.join("") + QString("concat=n=%1:v=1:a=0,setpts=N/(%2*TB),crop=%3:%4:%5:%6:exact=1[cropped]")
                                       .arg(segments.size())
                                       .arg(out.fps)
                                       .arg(crop.width())
                                       .arg(crop.height())
                                       .arg(crop.x())
                                       .arg(crop.y());
    return filters.join(';');
}

QString scaleTo(QSize size)
{
    return QString(";[cropped]scale=%1:%2:flags=lanczos,setsar=1[base]").arg(size.width()).arg(size.height());
}

// Treat the preset as a budget, not a demand to fill the file. CRF still
// governs easy scenes. Leave room for muxing and the initial VBV buffer.
QStringList mp4CodecOptions(const Output &out, double duration, bool audio)
{
    QStringList args;
    int audioKbps = audio ? 160 : 0;
    if (out.targetMB) {
        const double seconds = duration + qMin(.5, duration * .1);
        const int total = int(qMin(100000., out.targetMB * 8000. * .96 / seconds));
        if (audio)
            audioKbps = qBound(48, total / 8, 160);
        const int videoKbps = qMax(64, total - audioKbps);
        const int buffer = qMax(32, int(videoKbps * qMin(.5, duration * .1)));
        args << "-maxrate" << QString::number(videoKbps) + "k" << "-bufsize" << QString::number(buffer) + "k";
    }
    if (audio)
        args << "-c:a" << "aac" << "-b:a" << QString::number(audioKbps) + "k";
    return args;
}
} // namespace

bool Output::validFileName(const QString &name)
{
    if (name.isEmpty() || name.contains('/') || name == "." || name == "..")
        return false;
#ifdef Q_OS_WIN
    // Device names stay reserved with an extension, and ':' would select a data stream.
    static const QRegularExpression invalid(
        QStringLiteral(R"([\\<>:"|?*\x00-\x1f]|[ .]$|^(?:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³]) *(?:\.|$))"),
        QRegularExpression::CaseInsensitiveOption);
    return !invalid.match(name).hasMatch();
#else
    return true;
#endif
}

struct Exporter::GifJob {
    QTemporaryFile palette;
    QStringList inputs;
    QString graph;
    QSize size;
    qint64 targetBytes = 0;
    int pass = 0;
    bool loop = true;
};

Media probeMedia(const QString &path, QString *error)
{
    if (error)
        error->clear();
    auto failure = [error](const QString &message) {
        if (error)
            *error = message;
        return Media{};
    };
    if (!QFileInfo(path).isFile())
        return failure(i18n::text("找不到视频文件。", "Video file not found."));
    Media media;
    media.path = QFileInfo(path).absoluteFilePath();
    QProcess probe;
    probe.start(mediaTool("ffprobe"), {"-v", "error", "-of", "json", "-show_streams", "-show_entries",
                                       "format=duration", media.path});
    if (!probe.waitForStarted(3000))
        return failure(i18n::text("无法启动 ffprobe，请安装 FFmpeg。",
                                  "Could not start ffprobe. Check your FFmpeg installation."));
    if (!probe.waitForFinished(10000)) {
        probe.kill();
        probe.waitForFinished();
        return failure(i18n::text("读取视频超时。", "Timed out reading the video."));
    }
    const auto doc = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
    for (const auto &value : doc["streams"].toArray()) {
        const auto stream = value.toObject();
        const QString type = stream["codec_type"].toString();
        if (type == "audio" && media.audio.size() < 2) {
            QString title = stream["tags"].toObject()["title"].toString().trimmed();
            if (title.isEmpty())
                title = i18n::text("音轨 %1", "Track %1").arg(media.audio.size() + 1);
            else if (title == "系统声音" || title == "System audio")
                title = i18n::text("系统声音", "System audio");
            else if (title == "麦克风" || title == "Microphone")
                title = i18n::text("麦克风", "Microphone");
            media.audio << title;
        }
        if (type != "video" || !media.size.isEmpty() ||
            stream["disposition"].toObject()["attached_pic"].toInt())
            continue;
        media.size = QSize(stream["width"].toInt(), stream["height"].toInt());
        for (const auto &side : stream["side_data_list"].toArray())
            if (std::abs(side.toObject()["rotation"].toInt() % 180) == 90)
                media.size.transpose();
        media.duration = stream["duration"].toString().toDouble();
        double fps = rate(stream["avg_frame_rate"].toString());
        if (fps <= 0)
            fps = rate(stream["r_frame_rate"].toString());
        if (fps > 0)
            media.fps = fps;
    }
    if (media.duration <= 0)
        media.duration = doc["format"].toObject()["duration"].toString().toDouble();
    if (media.size.isEmpty() || media.duration <= 0 || !std::isfinite(media.duration))
        return failure(i18n::text("无法读取有效的视频画面或时长，请检查文件是否完整。",
                                  "Could not read the video or its duration. The file may be incomplete."));
    return media;
}

Exporter::Exporter(QObject *parent) : QObject(parent)
{
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        while (process_.canReadLine()) {
            const auto line = process_.readLine();
            if (!line.startsWith("out_time_us="))
                continue;
            const double fraction = line.mid(12).trimmed().toDouble() / (duration_ * 1e6);
            // The palette is pass zero. Reserve progress for size adjustments.
            constexpr int stages[] = {0, 30, 70, 90, 99};
            const int start = gif_ ? stages[gif_->pass] : 0;
            const int end = gif_ && (gif_->targetBytes || !gif_->pass) ? stages[gif_->pass + 1] : 99;
            emit progress(start + int((end - start) * qBound(0., fraction, 1.)));
        }
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError code) {
        if (code == QProcess::FailedToStart)
            complete(false);
    });
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
                complete(status == QProcess::NormalExit && code == 0);
            });
}

Exporter::~Exporter()
{
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished();
    }
}

void Exporter::start(const Media &m, const Edit &edit, const Output &out)
{
    if (busy())
        return;
    destination_ = QFileInfo(out.path).absoluteFilePath();
    if (!Output::validFileName(QFileInfo(out.path).fileName()) || QFileInfo(destination_).isDir())
        return emit failed(i18n::text("请选择导出文件。", "Choose an export file."));
    if (sameFile(m.path, destination_))
        return emit failed(i18n::text("不能覆盖原始素材，请另选文件名。",
                                      "Choose another name to avoid overwriting the source file."));
    if (!QFileInfo(m.path).isFile())
        return emit failed(i18n::text("找不到原始素材。", "Source file not found."));
    if (out.targetMB < 0)
        return emit failed(i18n::text("压缩目标无效。", "Invalid target size."));
    if (out.size.isEmpty() || out.fps < 1 ||
        (!edit.crop.isEmpty() && !QRect(QPoint(), m.size).contains(edit.crop)))
        return emit failed(i18n::text("请检查画面范围、尺寸、帧率或播放速度。",
                                      "Check the crop area, resolution, frame rate and playback speed."));
    if (!out.gif && (out.size.width() % 2 || out.size.height() % 2))
        return emit failed(
            i18n::text("MP4 的宽度和高度需要为偶数。", "MP4 width and height must be even numbers."));

    duration_ = 0;
    double prev = 0;
    for (const auto &s : edit.spans) {
        if (s.start < prev || !validClip(s, m.duration))
            return emit failed(i18n::text("剪辑片段范围无效。", "Invalid clip range."));
        duration_ += s.duration();
        prev = s.end;
    }
    if (duration_ <= 0 || !std::isfinite(duration_))
        return emit failed(i18n::text("没有可导出的片段。", "No clips to export."));

    bool audio = false;
    for (int t = 0; out.audio && !out.gif && t < m.audio.size() && t < 2; ++t) {
        if (!(edit.volume[t] >= 0 && edit.volume[t] <= 2))
            return emit failed(i18n::text("音轨音量无效。", "Invalid track volume."));
        if (!edit.detached) {
            audio = true;
            continue;
        }
        double end = 0;
        for (const auto &s : edit.audio[t]) {
            if (!validClip(s, m.duration) || !std::isfinite(s.at) || s.at < end - 1e-7 ||
                !(s.gain >= 0 && s.gain <= 2))
                return emit failed(i18n::text("音频片段范围、速度或音量无效。",
                                              "Invalid audio clip range, speed or volume."));
            end = s.at + s.duration();
            audio |= s.at < duration_;
        }
    }

    const QDir dir = QFileInfo(destination_).absoluteDir();
    target_ = std::make_unique<QTemporaryFile>(dir.filePath(".kiey-XXXXXX"));
    if (!target_->open()) {
        target_.reset();
        return emit failed(i18n::text("无法在目标目录创建文件，请检查写入权限。",
                                      "Could not create the export file. Check folder permissions."));
    }
    const auto path = target_->fileName();
    target_->close();
    canceling_ = false;
    const double offset = qMax(0., edit.spans.first().start - 1.);
    QStringList args{"-nostdin",
                     "-v",
                     "error",
                     "-y",
                     "-progress",
                     "pipe:1",
                     "-abort_on",
                     "empty_output_stream",
                     "-filter_complex_threads",
                     "3",
                     "-threads:v",
                     "2",
                     "-ss",
                     decimal(offset),
                     "-t",
                     decimal(prev - offset),
                     "-i",
                     m.path};
    const auto plan = edits::playbackPlan(edit);
    const QString graph = videoGraph(m, plan, out, offset);
    QString base = graph + scaleTo(out.size);
    if (audio) {
        // Detached audio can refer to source ranges outside all remaining
        // video clips. Seek its input independently without decoding more video.
        double audioOffset = offset;
        int input = 0;
        if (plan.detached) {
            const auto range = audiofilters::sourceRange(m, plan, 0, duration_);
            if (range.end > range.start) {
                audioOffset = qMax(0., range.start - 1.);
                args << "-ss" << decimal(audioOffset) << "-t" << decimal(range.end - audioOffset) << "-vn"
                     << "-i" << m.path;
                input = 1;
            }
        }
        base += ";" + audiofilters::graph(m, plan, audioOffset, 0, duration_, input);
    }
    if (out.gif) {
        // Palette generation stays separate to avoid buffering uncompressed frames.
        gif_ = std::make_unique<GifJob>();
        if (!gif_->palette.open()) {
            gif_.reset();
            target_.reset();
            return emit failed(
                i18n::text("无法创建临时调色板。", "Could not create a temporary color palette."));
        }
        gif_->palette.close();
        gif_->inputs = args;
        gif_->graph = graph;
        gif_->size = out.size;
        gif_->loop = out.loop;
        gif_->targetBytes = qint64(out.targetMB) * 1000000;
        args << "-filter_complex"
             << base + ";[base]split[time][colors];[colors]palettegen=max_colors=" +
                    QString::number(out.colors) + "[palette]"
             << "-map" << "[time]" << "-f" << "null" << "-"
             << "-map" << "[palette]" << "-frames:v" << "1" << "-c:v" << "png"
             << "-f" << "image2" << "-update" << "1" << gif_->palette.fileName();
    } else {
        args << "-filter_complex" << base << "-map" << "[base]"
             << "-c:v" << "libx264" << "-threads:v" << "4" << "-preset" << "veryfast"
             << "-crf" << QString::number(out.crf) << "-pix_fmt" << "yuv420p" << "-movflags" << "+faststart";
        if (audio)
            args << "-map" << "[sound]";
        args << mp4CodecOptions(out, duration_, audio);
        args << "-f" << "mp4" << path;
    }
    process_.start(mediaTool("ffmpeg"), args);
}

void Exporter::renderGif()
{
    ++gif_->pass;
    auto args = gif_->inputs;
    args << "-i" << gif_->palette.fileName() << "-filter_complex"
         << gif_->graph + scaleTo(gif_->size) + ";[base][1:v]paletteuse=dither=bayer:diff_mode=rectangle[gif]"
         << "-map" << "[gif]" << "-loop" << (gif_->loop ? "0" : "-1") << "-f" << "gif" << target_->fileName();
    process_.start(mediaTool("ffmpeg"), args);
}

void Exporter::cancel()
{
    if (!busy())
        return;
    canceling_ = true;
    process_.kill();
}

void Exporter::complete(bool ok)
{
    if (ok && !canceling_ && gif_) {
        if (!gif_->pass)
            return renderGif();
        // GIF has no bitrate control. Measure real output and allow up to two
        // smaller renders from the source, retaining the palette and timing.
        const qint64 bytes = QFileInfo(target_->fileName()).size();
        const int longest = qMax(gif_->size.width(), gif_->size.height());
        if (gif_->targetBytes && gif_->pass < 3 && longest > 128 && bytes > gif_->targetBytes * 1.04) {
            // Shrinking also removes fine detail. Start gently to keep small
            // text readable, then correct once more if still over budget.
            const auto factor = std::pow(.96 * gif_->targetBytes / bytes, gif_->pass == 1 ? .42 : .55);
            const int side = qMax(128, qRound(longest * factor));
            gif_->size = gif_->size.scaled(side, side, Qt::KeepAspectRatio).expandedTo({1, 1});
            return renderGif();
        }
    }

    QString error;
    if (!canceling_) {
        const auto temp = target_->fileName();
        if (process_.error() == QProcess::FailedToStart)
            error = i18n::text("无法启动 ffmpeg，请确认已安装 FFmpeg。",
                               "Could not start FFmpeg. Check that it is installed.");
        else if (!ok || QFileInfo(temp).size() == 0) {
            const auto detail = QString::fromLocal8Bit(process_.readAllStandardError().right(800)).trimmed();
            error = i18n::text("导出失败。\n", "Export failed.\n") +
                    (detail.isEmpty() ? process_.errorString() : detail);
        } else {
#ifdef Q_OS_WIN
            // QTemporaryFile::close can retain its native handle for reopening.
            // Release ownership before atomically replacing the destination.
            target_->setAutoRemove(false);
            target_.reset();
            const auto from = QDir::toNativeSeparators(temp).toStdWString();
            const auto to = QDir::toNativeSeparators(destination_).toStdWString();
            const bool saved = MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
            if (!saved)
                QFile::remove(temp);
#else
            const bool saved = ::rename(QFile::encodeName(temp), QFile::encodeName(destination_)) == 0;
            if (saved)
                target_->setAutoRemove(false);
#endif
            if (!saved)
                error = i18n::text("无法保存文件，请检查目标路径和权限。",
                                   "Could not save the file. Check the path and permissions.");
        }
    }
    gif_.reset();
    target_.reset();
    if (canceling_)
        emit canceled();
    else if (!error.isEmpty())
        emit failed(error);
    else {
        emit progress(100);
        emit finished(destination_);
    }
}
