#pragma once

#include <QRect>
#include <QSize>
#include <QStringList>
#include <QVector>

// Source ranges are half open. Video is packed in order. Detached audio has
// its own start time on the finished timeline and an independent gain.
struct Span {
    double start = 0;
    double end = 0;
    double speed = 1;
    double at = 0;
    double gain = 1;
    double duration() const { return (end - start) / speed; }
};

struct Media {
    QString path;
    QSize size;
    double duration = 0;
    double fps = 30;
    QStringList audio; // audio streams in file order, up to two
};

struct Edit {
    QVector<Span> spans;
    QRect crop;                // empty = original frame, in source pixels
    double volume[2] = {1, 1}; // 0 to 2
    bool detached = false;
    QVector<Span> audio[2];
};
