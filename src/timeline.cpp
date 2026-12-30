#include "timeline.h"
#include "i18n.h"
#include "strip.h"
#include "ui.h"
#include <cmath>

namespace
{
constexpr int trackX = 150;
constexpr int top = 33;
constexpr int pad = 20;
constexpr int videoH = 54;
constexpr int audioH = 38;
constexpr int gap = 6;
constexpr int handle = 8;
} // namespace

Timeline::Timeline(const Media &m) : media(m)
{
    setObjectName("timeline");
    setMouseTracking(true);
    setFixedHeight(top + videoH + audioH * m.audio.size() + 14);
    scroll = new QScrollBar(Qt::Horizontal, this);
    scroll->hide();
    connect(scroll, &QScrollBar::valueChanged, this, [this] { update(); });
    for (int t = 0; t < m.audio.size(); ++t) {
        auto b = levels[t] = ui::button("100%", "gain");
        b->setParent(this);
        b->setGeometry(trackX - 61, laneRect(t).center().y() - 13, 49, 28);
        b->setAccessibleName(m.audio[t] + i18n::text("音量", " volume"));
        b->setToolTip(m.audio[t] + i18n::text(" · 调节整轨音量", " · Adjust track volume"));
        connect(b, &QPushButton::clicked, this, [this, t] { volumeMenu(t); });
    }
    auto strip = new Strip(m, this);
    connect(strip, &Strip::thumbnails, this, [this](QVector<QImage> images) {
        tiles = std::move(images);
        update();
    });
    connect(strip, &Strip::peaks, this, [this](int i, QVector<float> levels) {
        if (i < 0 || i >= 2)
            return;
        peaks[i] = std::move(levels);
        update();
    });
}

void Timeline::volumeMenu(int t)
{
    QMenu menu(this);
    auto row = new QWidget;
    auto box = ui::row(10);
    box->setContentsMargins(9, 5, 10, 5);
    row->setLayout(box);
    auto mute = ui::tool("speaker", i18n::text("静音 / 恢复", "Mute / unmute"));
    auto slider = new QSlider(Qt::Horizontal);
    slider->setAccessibleName(media.audio[t] + i18n::text("音量", " volume"));
    slider->setRange(0, 200);
    slider->setFixedWidth(166);
    auto value = ui::label({}, "strong");
    value->setFixedWidth(46);
    box->addWidget(mute);
    box->addWidget(slider);
    box->addWidget(value);
    auto action = new QWidgetAction(&menu);
    action->setDefaultWidget(row);
    menu.addAction(action);
    auto showValue = [=](int v) {
        value->setText(QString::number(v) + "%");
        mute->setIcon(ui::icon(v == 0 ? "mute" : "speaker"));
    };
    const int initial = qRound(edit.volume[t] * 100);
    slider->setValue(initial);
    showValue(initial);
    connect(slider, &QSlider::valueChanged, row, showValue);
    auto commit = [=] {
        if (qRound(edit.volume[t] * 100) != slider->value())
            emit volumeChanged(t, slider->value() / 100.);
    };
    connect(slider, &QSlider::sliderReleased, row, commit);
    connect(mute, &QPushButton::clicked, row, [=] {
        slider->setValue(slider->value() ? 0 : initial ? initial : 100);
        commit();
    });
    menu.exec(levels[t]->mapToGlobal(QPoint(0, -58)));
    commit();
}

void Timeline::setEdit(const Edit &e)
{
    cancelDrag();
    edit = e;
    lanes[0] = edits::videoTrack(edit);
    videoDuration = edits::length(edit);
    extent = videoDuration;
    for (int t = 0; t < media.audio.size(); ++t) {
        levels[t]->setText(edit.volume[t] == 0 ? i18n::text("静音", "Muted")
                                               : QString::number(qRound(edit.volume[t] * 100)) + "%");
        auto &audio = lanes[t + 1];
        audio = edit.detached ? edit.audio[t] : lanes[0];
        if (!audio.isEmpty())
            extent = qMax(extent, audio.constLast().at + audio.constLast().duration());
    }
    updateScale();
}
void Timeline::setPosition(double t)
{
    position = t;
    if (drag == Idle && (xAt(t) < trackX || xAt(t) > width() - pad))
        scroll->setValue(qRound(t * scale()) - viewportWidth() / 5);
    update();
}
void Timeline::select(edits::Clip id)
{
    selected = id;
    update();
}
int Timeline::viewportWidth() const
{
    return qMax(1, width() - trackX - pad);
}
double Timeline::scale() const
{
    return viewportWidth() * std::exp2(zoom / 10.) / extent;
}
int Timeline::xAt(double t) const
{
    return trackX + qRound(t * scale()) - scroll->value();
}
double Timeline::timeAt(int x) const
{
    return qBound(0., (x - trackX + scroll->value()) / scale(), extent);
}
void Timeline::updateScale()
{
    scroll->setPageStep(viewportWidth());
    scroll->setRange(0, qRound(extent * scale()) - viewportWidth());
    scroll->setVisible(zoom > 0);
    update();
}
void Timeline::setZoom(int level)
{
    level = qBound(0, level, 60);
    if (level == zoom)
        return;
    const double center = position * scale() - scroll->value();
    zoom = level;
    updateScale();
    scroll->setValue(qRound(position * scale() - qBound(0., center, double(viewportWidth()))));
    emit zoomChanged(zoom);
}
void Timeline::resizeEvent(QResizeEvent *)
{
    scroll->setGeometry(trackX, height() - 8, viewportWidth(), 7);
    updateScale();
}
QRect Timeline::laneRect(int t) const
{
    int y = t < 0 ? top : top + videoH + gap + t * audioH;
    return {trackX, y, viewportWidth(), t < 0 ? videoH : audioH - gap};
}
QRect Timeline::clipRect(edits::Clip id) const
{
    auto s = lanes[id.track + 1].at(id.index);
    auto r = laneRect(id.track);
    r.setLeft(xAt(s.at));
    r.setRight(qMax(r.left(), xAt(s.at + s.duration()) - 1));
    return r;
}
int Timeline::trackAt(int y) const
{
    for (int t = -1; t < media.audio.size(); ++t)
        if (laneRect(t).contains(trackX, y))
            return t;
    return -2;
}

void Timeline::drawClip(QPainter &p, edits::Clip id, Span s, QRect r, bool active, bool mic)
{
    if (r.right() < trackX || r.left() > width() - pad)
        return;
    const int t = id.track;
    const QColor blue("#087af5");
    const auto rect = QRectF(r).adjusted(1.2, 1, -1.2, -1);
    if (rect.width() <= 1) {
        p.fillRect(r, active ? blue : QColor("#a4b5c8"));
        return;
    }
    QPainterPath mask;
    mask.addRoundedRect(rect, 6, 6);
    p.save();
    p.setClipPath(mask, Qt::IntersectClip);
    const int left = qMax(r.left(), trackX), right = qMin(r.right(), width() - pad);
    const auto sourceTime = [&](int x) { return s.start + (x - r.left()) * (s.end - s.start) / r.width(); };
    if (id.video()) {
        p.fillRect(r, QColor("#e0e8f3"));
        if (!tiles.isEmpty()) {
            const int tileWidth = qMax(1, qRound(double(r.width()) / qMax(1, qRound(r.width() / 91.))));
            int x = r.left() + (left - r.left()) / tileWidth * tileWidth;
            for (; x <= right; x += tileWidth) {
                const int i = int(sourceTime(x + tileWidth / 2) * tiles.size() / media.duration);
                auto &img = tiles.at(qBound(0, i, int(tiles.size()) - 1));
                QRect tile(x, r.top(), tileWidth, r.height());
                QRect src(QPoint(), tile.size().scaled(img.size(), Qt::KeepAspectRatio));
                src.moveCenter(img.rect().center());
                p.drawImage(tile, img, src);
            }
        }
        if (active)
            p.fillRect(r, QColor(8, 122, 245, 24));
        QString title = QString("%1").arg(id.index + 1, 2, 10, QChar('0'));
        if (s.speed != 1)
            title += "   " + QString::number(s.speed) + "×";
        const int w = p.fontMetrics().horizontalAdvance(title) + 12;
        if (right - left > w + 22) {
            const QRect badge(left + (active ? 12 : 6), r.top() + 6, w, 19);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(22, 30, 42, 193));
            p.drawRoundedRect(badge, 5, 5);
            p.setPen(Qt::white);
            p.drawText(badge, Qt::AlignCenter, title);
        }
    } else {
        p.fillRect(r, QColor(mic ? "#d9f4ed" : "#deedff"));
        p.setPen(QColor(mic ? "#19987e" : "#4386d9"));
        const auto &samples = peaks[t];
        const double volume = edit.volume[t] * s.gain;
        const int y = r.center().y();
        p.setRenderHint(QPainter::Antialiasing, false);
        p.drawLine(left, y, right, y);
        if (!samples.isEmpty()) {
            for (int x = left; x < right; x += 2) {
                const int index = int(sourceTime(x) * samples.size() / media.duration);
                const auto sample = samples.at(qBound(0, index, int(samples.size()) - 1));
                int h = qMin(13, qRound(17 * std::sqrt(sample * volume)));
                p.drawLine(x, y - h, x, y + h);
            }
        }
        if (!volume)
            p.fillRect(r, QColor(247, 248, 250, 140));
    }
    p.restore();
    const bool linked = t >= 0 && !edit.detached && selected.index == id.index;
    const auto outline = linked ? QColor(8, 122, 245, 120) : QColor(53, 75, 103, 43);
    p.setPen(QPen(active ? blue : outline, active ? 2.2 : 1.));
    p.setBrush(Qt::NoBrush);
    p.drawPath(mask);
    if (active && r.width() >= 22) {
        p.save();
        p.setClipPath(mask, Qt::IntersectClip);
        for (int x : {r.left(), r.right() - handle + 1}) {
            p.fillRect(QRect(x, r.y(), handle, r.height()), blue);
            p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(x + 4, r.center().y() - 5, x + 4, r.center().y() + 6);
        }
        p.restore();
    }
}

void Timeline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    auto f = font();
    f.setPixelSize(12);
    p.setFont(f);
    const double raw = 85 / scale();
    const double mag = std::pow(10., std::floor(std::log10(raw)));
    const double step = (raw <= 2 * mag ? 2 : raw <= 5 * mag ? 5 : 10) * mag;
    const int first = int(timeAt(trackX) / step);
    for (int tick = first; tick * step < extent + 1e-7; ++tick) {
        const double t = tick * step;
        const int x = xAt(t);
        if (x > width() - pad)
            break;
        if (x >= trackX) {
            p.setPen(QColor("#6a7380"));
            QString stamp = ui::timecode(t, step < 1);
            if (step < .01)
                stamp = QString::number(t, 'f', 3) + "s";
            p.drawText(QRect(qMin(x - 36, width() - 72), 0, 72, 18), Qt::AlignCenter, stamp);
        }
        p.setPen(QColor("#c4cbd4"));
        for (int j = 0; j < 5; ++j) {
            const int px = xAt(t + j * step / 5);
            if (px >= trackX && px <= width() - pad)
                p.drawLine(px, j ? 25 : 21, px, 28);
        }
    }
    for (int t = -1; t < media.audio.size(); ++t) {
        auto lane = laneRect(t);
        const int y = lane.center().y();
        auto title = t < 0 ? i18n::text("视频", "Video") : media.audio[t];
        const bool mic =
            t == 1 || title.contains("麦克风") || title.contains("Microphone", Qt::CaseInsensitive);
        // Keep full track names in the volume controls, but fit the narrow timeline gutter.
        if (title == "Microphone")
            title = "Mic";
        else if (title == "System audio")
            title = "System";
        ui::icon(t < 0 ? "film"
                 : mic ? "mic"
                       : "speaker",
                 mic ? "#148775" : "#485363")
            .paint(&p, 1, y - 9, 18, 18);
        p.setPen(QColor("#3c4654"));
        p.drawText(QRect(25, y - 12, 62, 24), Qt::AlignVCenter,
                   p.fontMetrics().elidedText(title, Qt::ElideRight, 62));
        if (t < 0) {
            p.setPen(QColor("#788290"));
            const auto count = edit.spans.size();
            p.drawText(QRect(trackX - 72, y - 12, 71, 24), Qt::AlignCenter,
                       i18n::text("%1 段", count == 1 ? "%1 clip" : "%1 clips").arg(count));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f2f4f7"));
        p.drawRoundedRect(lane, 7, 7);
        p.save();
        p.setClipRect(lane.adjusted(0, -2, 0, 2));
        const auto &track = lanes[t + 1];
        for (int i = 0; i < track.size(); ++i) {
            edits::Clip id{t, i};
            const bool active = selected.track == t && selected.index == i;
            auto r = clipRect(id);
            auto s = track[i];
            if (active && (drag == Left || drag == Right || drag == Move)) {
                s = preview;
                r.setLeft(xAt(s.at));
                r.setRight(xAt(s.at + s.duration()) - 1);
            }
            drawClip(p, id, s, r, active, mic);
        }
        if (extent > videoDuration + 1e-7) {
            const int end = xAt(videoDuration);
            p.fillRect(QRect(end, lane.top(), qMax(0, width() - end), lane.height()),
                       QColor(249, 250, 252, 168));
            p.setPen(QPen(QColor("#939da9"), 1, Qt::DashLine));
            p.drawLine(end, lane.top(), end, lane.bottom());
        }
        p.restore();
    }
    const int x = xAt(position);
    if (x < trackX || x > width() - pad)
        return;
    const int y = height() - 12;
    p.setPen(QPen(QColor(255, 255, 255, 200), 4));
    p.drawLine(x, 26, x, y);
    p.setPen(QPen(QColor("#202530"), 2));
    p.drawLine(x, 26, x, y);
    p.setBrush(QColor("#202530"));
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygon({{x - 5, 18}, {x + 5, 18}, {x + 5, 24}, {x, 30}, {x - 5, 24}}));
}

Timeline::Drag Timeline::edgeAt(QPoint pt) const
{
    if (!selected.valid(edit) || trackAt(pt.y()) != selected.track)
        return Idle;
    const auto r = clipRect(selected);
    if (r.width() < 22 || !r.contains(pt))
        return Idle;
    if (pt.x() - r.left() < handle)
        return Left;
    if (r.right() - pt.x() < handle)
        return Right;
    return selected.video() ? Idle : Move;
}

void Timeline::seekAt(int x, int t)
{
    double time = timeAt(x);
    if (t < -1)
        t = selected.track;
    if (!edit.detached)
        t = -1;
    int i = edits::indexAt(lanes[t + 1], time);
    // An empty spot on a detached track must never select or delete video.
    if (i < 0) {
        if (t >= 0 || time > videoDuration + 1e-8)
            return emit scrub(time, {t, -1});
        i = lanes[0].size() - 1;
    }
    const auto s = lanes[t + 1].at(i);
    // Keep clicks just inside a cut on the intended side of that cut.
    if (time < s.at + s.duration() - 1e-8)
        time = s.at + qBound(0., edits::sourceAt(s, time, media.fps) - s.start,
                             qMax(0., s.end - s.start - 1. / media.fps)) /
                          s.speed;
    emit scrub(time, {t, i});
}

void Timeline::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton && e->button() != Qt::RightButton)
        return;
    press = e->pos();
    if (press.x() < trackX || press.x() > width() - pad)
        return;
    const int t = trackAt(press.y());
    if (e->button() == Qt::RightButton) {
        seekAt(press.x(), t);
        emit menuRequested(mapToGlobal(press));
        return;
    }
    drag = edgeAt(press);
    if (drag == Left || drag == Right) {
        preview = selected.timed(edit);
        emit scrub(drag == Left ? preview.at : preview.at + preview.duration(), selected);
        return;
    }
    seekAt(press.x(), t);
    if (selected.valid(edit) && !selected.video() && t == selected.track) {
        drag = Move;
        preview = selected.timed(edit);
    } else
        drag = Seek;
}
void Timeline::mouseMoveEvent(QMouseEvent *e)
{
    const auto pt = e->pos();
    if (drag == Idle) {
        const auto mode = edgeAt(pt);
        setCursor(mode == Move       ? Qt::OpenHandCursor
                  : mode != Idle     ? Qt::SizeHorCursor
                  : pt.x() >= trackX ? Qt::PointingHandCursor
                                     : Qt::ArrowCursor);
        return;
    }
    if (drag == Seek) {
        seekAt(pt.x(), trackAt(press.y()));
        return;
    }
    const auto original = selected.timed(edit);
    const double delta = (pt.x() - press.x()) / scale();
    if (drag == Move) {
        setCursor(Qt::ClosedHandCursor);
        const auto &lane = selected.lane(edit);
        const int i = selected.index;
        const double lo = i ? lane[i - 1].at + lane[i - 1].duration() : 0;
        const double hi = (i + 1 < lane.size() ? lane[i + 1].at : extent) - original.duration();
        preview.at = qBound(lo, original.at + delta, qMax(lo, hi));
    } else {
        const auto target = original.at + (drag == Right ? original.duration() : 0.) + delta;
        preview = edits::trimmed(edit, selected, drag == Left, target, media);
        emit scrub(drag == Left ? preview.at : preview.at + preview.duration(), selected);
    }
    update();
}

void Timeline::mouseReleaseEvent(QMouseEvent *e)
{
    if (drag == Idle || e->button() != Qt::LeftButton)
        return;
    if (press != e->pos())
        mouseMoveEvent(e);
    const auto mode = drag;
    cancelDrag();
    if (mode != Seek && selected.valid(edit)) {
        auto old = selected.timed(edit);
        if (old.start != preview.start || old.end != preview.end || qAbs(old.at - preview.at) > 1e-7)
            emit adjusted(selected, preview);
    }
}
void Timeline::cancelDrag()
{
    drag = Idle;
    unsetCursor();
    update();
}
void Timeline::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers().testFlag(Qt::ControlModifier)) {
        setZoom(zoom + (e->angleDelta().y() > 0 ? 3 : -3));
    } else {
        const auto delta = e->angleDelta();
        scroll->setValue(scroll->value() - (delta.x() ? delta.x() : delta.y()));
    }
    e->accept();
}
