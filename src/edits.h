#pragma once

#include "media.h"

namespace edits
{
// Contiguous pieces with identical speed need only one decoder pass.
inline Edit playbackPlan(const Edit &edit)
{
    Edit plan = edit;
    plan.spans.clear();
    for (const auto &clip : edit.spans) {
        if (!plan.spans.isEmpty() && plan.spans.last().end == clip.start &&
            plan.spans.last().speed == clip.speed)
            plan.spans.last().end = clip.end;
        else
            plan.spans.append(clip);
    }
    return plan;
}

inline double length(const Edit &edit)
{
    double result = 0;
    for (const auto &span : edit.spans)
        result += span.duration();
    return result;
}

// A cut closes the gap on the finished timeline. At a join, seek to the
// first frame of the following clip, even if it is far away in the source.
inline double toSource(const Edit &edit, double time)
{
    for (const auto &span : edit.spans) {
        if (time < span.duration() - 1e-8)
            return span.start + qMax(0., time) * span.speed;
        time -= span.duration();
    }
    return edit.spans.isEmpty() ? 0. : edit.spans.last().end;
}

inline double toProject(const Edit &edit, double source)
{
    double time = 0;
    for (const auto &span : edit.spans) {
        if (source <= span.end)
            return time + qMax(0., source - span.start) / span.speed;
        time += span.duration();
    }
    return time;
}

inline QVector<Span> videoTrack(const Edit &edit)
{
    auto clips = edit.spans;
    double at = 0;
    for (auto &clip : clips) {
        clip.at = at;
        at += clip.duration();
    }
    return clips;
}

inline QVector<Span> audioTrack(const Edit &edit, int track)
{
    return edit.detached ? edit.audio[track] : videoTrack(edit);
}

// -1 is the video track. Linked audio always edits its parent video clip.
struct Clip {
    int track = -1;
    int index = 0;

    bool video() const { return track < 0; }
    const QVector<Span> &lane(const Edit &e) const { return video() ? e.spans : e.audio[track]; }
    QVector<Span> &lane(Edit &e) const { return video() ? e.spans : e.audio[track]; }
    bool valid(const Edit &e) const { return index >= 0 && index < lane(e).size(); }
    Span timed(const Edit &e) const
    {
        auto s = lane(e).at(index);
        if (video())
            s.at = toProject(e, s.start);
        return s;
    }
};

inline int indexAt(const QVector<Span> &track, double time)
{
    for (int i = 0; i < track.size(); ++i) {
        auto &s = track[i];
        if (time >= s.at - 1e-8 && time < s.at + s.duration() - 1e-8)
            return i;
    }
    return -1;
}

inline void detach(Edit &e, int tracks)
{
    if (e.detached)
        return;
    for (int i = 0; i < tracks; ++i)
        e.audio[i] = videoTrack(e);
    e.detached = true;
}

inline double sourceAt(Span s, double time, double fps)
{
    return qRound64((s.start + (time - s.at) * s.speed) * fps) / fps;
}

inline bool canSplit(Span s, double source, double fps)
{
    const double frame = 1. / fps - 1e-7;
    return source - s.start >= frame && s.end - source >= frame;
}

inline bool split(Edit &e, Clip id, double time, double fps)
{
    if (!id.valid(e))
        return false;
    auto s = id.timed(e);
    const double source = sourceAt(s, time, fps);
    if (!canSplit(s, source, fps))
        return false;
    auto &track = id.lane(e);
    track[id.index].end = source;
    if (!id.video())
        s.at += track[id.index].duration();
    else
        s.at = 0;
    s.start = source;
    track.insert(id.index + 1, s);
    return true;
}

// Dragging an edge can recover trimmed material but cannot cross another
// clip. Video closes gaps, while detached audio keeps its original placement.
inline Span trimmed(const Edit &e, Clip id, bool left, double time, const Media &m)
{
    auto s = id.timed(e);
    const auto &track = id.lane(e);
    double lo = 0., hi = m.duration;
    if (id.index > 0) {
        const auto &prev = track[id.index - 1];
        lo = id.video() ? prev.end : s.start + (prev.at + prev.duration() - s.at) * s.speed;
    } else if (!id.video())
        lo = s.start - s.at * s.speed;
    if (id.index + 1 < track.size()) {
        const auto &next = track[id.index + 1];
        hi = id.video() ? next.start : s.start + (next.at - s.at) * s.speed;
    }
    const auto source = sourceAt(s, time, m.fps);
    const double frame = qMin(s.end - s.start, 1. / m.fps);
    if (left) {
        const auto start = qBound(qBound(0., lo, s.start), source, qMax(s.start, s.end - frame));
        s.at = qMax(0., s.at + (start - s.start) / s.speed);
        s.start = start;
    } else
        s.end = qBound(qMin(s.end, s.start + frame), source, qBound(s.end, hi, m.duration));
    return s;
}

inline void retime(Edit &e, Clip id, double speed)
{
    auto &lane = id.lane(e);
    auto &s = lane[id.index];
    const double before = s.duration();
    s.speed = speed;
    if (!id.video()) {
        const double delta = s.duration() - before;
        for (int i = id.index + 1; i < lane.size(); ++i)
            lane[i].at += delta;
    }
}
} // namespace edits
