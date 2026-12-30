#pragma once

#include "edits.h"

// Audio is placed in finished-timeline seconds. Both preview and export use the
// same graph so cuts, clock changes, silence and per-clip gains stay in sync.
namespace audiofilters
{
inline QVector<Span> clips(const Edit &edit, int track, double from, double duration)
{
    QVector<Span> result;
    for (auto part : edits::audioTrack(edit, track)) {
        const double begin = qMax(from, part.at);
        const double end = qMin(from + duration, part.at + part.duration());
        part.gain *= edit.volume[track];
        if (part.gain <= 0 || end - begin < 1. / 48000)
            continue;
        part.end = part.start + (end - part.at) * part.speed;
        part.start += (begin - part.at) * part.speed;
        part.at = begin - from;
        if (!result.isEmpty()) {
            auto &last = result.last();
            if (last.speed == part.speed && last.gain == part.gain &&
                qAbs(last.at + last.duration() - part.at) < 1e-7 && qAbs(last.end - part.start) < 1e-7) {
                last.end = part.end;
                continue;
            }
        }
        result.append(part);
    }
    return result;
}

inline Span sourceRange(const Media &media, const Edit &edit, double from, double duration)
{
    Span result;
    for (int t = 0; t < media.audio.size() && t < 2; ++t) {
        for (const auto &part : clips(edit, t, from, duration)) {
            result.start = result.end ? qMin(result.start, part.start) : part.start;
            result.end = qMax(result.end, part.end);
        }
    }
    return result;
}

inline QString graph(const Media &media, const Edit &edit, double offset, double from, double duration,
                     int input = 0)
{
    const auto samples = [](double seconds) { return qRound64(seconds * 48000); };
    const auto silence = [](qint64 count) {
        return QString("anullsrc=r=48000:cl=stereo,aformat=sample_fmts=fltp,atrim=end_sample=%1").arg(count);
    };
    QStringList filters, tracks;
    for (int t = 0; t < media.audio.size() && t < 2; ++t) {
        const auto parts = clips(edit, t, from, duration);
        if (parts.isEmpty())
            continue;

        // Decode once per track, preserving a delayed microphone's leading silence.
        QStringList sources;
        qint64 last = 0;
        for (const auto &part : parts) {
            sources << QString("[src%1_%2]").arg(t).arg(sources.size());
            last = qMax(last, samples(part.end - offset));
        }
        filters << QString("[%1:a:%2]aresample=48000:async=1:first_pts=0,"
                           "aformat=sample_fmts=fltp:channel_layouts=stereo,apad=whole_len=%3,asplit=%4")
                           .arg(input)
                           .arg(t)
                           .arg(last)
                           .arg(parts.size()) +
                       sources.join("");

        QStringList seq;
        qint64 cursor = 0;
        for (int i = 0; i < parts.size(); ++i) {
            const auto &part = parts[i];
            const auto start = samples(part.at);
            const auto end = samples(part.at + part.duration());
            if (start > cursor) {
                seq << QString("[gap%1_%2]").arg(t).arg(i);
                filters << silence(start - cursor) + seq.last();
            }
            auto trim = QString("atrim=start_sample=%1:end_sample=%2,asetpts=PTS-STARTPTS,volume=%3,")
                            .arg(qMax(0LL, samples(part.start - offset)))
                            .arg(samples(part.end - offset))
                            .arg(part.gain);
            // atempo needs a short lookahead. Round cumulative boundaries to
            // samples and enforce exact output lengths to avoid accumulated drift.
            if (part.speed != 1)
                trim += QString("apad=pad_len=2048,atempo=%1,").arg(part.speed);
            trim += QString("apad=whole_len=%1,atrim=end_sample=%1").arg(end - start);
            seq << QString("[p%1_%2]").arg(t).arg(i);
            filters << sources.at(i) + trim + seq.last();
            cursor = end;
        }
        tracks << QString("[track%1]").arg(t);
        filters << seq.join("") + QString("concat=n=%1:v=0:a=1").arg(seq.size()) + tracks.last();
    }
    if (tracks.isEmpty())
        return silence(samples(duration)) + "[sound]";
    const QString mix = tracks.size() == 2 ? "amix=inputs=2:normalize=0," : "";
    filters << tracks.join("") + mix +
                   QString("alimiter=level=0:attack=1,apad=whole_len=%1,atrim=end_sample=%1[sound]")
                       .arg(samples(duration));
    return filters.join(';');
}
} // namespace audiofilters
