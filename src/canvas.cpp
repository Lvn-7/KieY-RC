#include "canvas.h"
#include "i18n.h"

namespace
{
// Fit the preset to the source or the current drag, rounding to even output pixels.
QSize fitted(QSize limits, QSize ratio, QSize delta = {})
{
    const int w = limits.width() & ~1, h = limits.height() & ~1;
    if (ratio.isEmpty())
        return {w, h};
    const double r = double(ratio.width()) / ratio.height();
    double height = qMin(double(h), w / r);
    if (delta.isValid()) {
        // Project onto the aspect diagonal so even a horizontal drag resizes both axes.
        height = qMin(height, (delta.width() * r + delta.height()) / (1. + r * r));
    }
    return {qRound(height * r / 2) * 2, qRound(height / 2) * 2};
}
} // namespace

Canvas::Canvas(QSize size) : source(size)
{
    setMinimumSize(280, 144);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::ClickFocus);
    setCursor(Qt::PointingHandCursor);
}

QRect Canvas::fitAspect(QSize source, QSize ratio)
{
    if (source.isEmpty() || ratio.isEmpty())
        return {};
    const QSize size = fitted(source, ratio);
    if (size.isEmpty() || size == source)
        return {};
    return QRect((source.width() - size.width()) / 2, (source.height() - size.height()) / 2, size.width(),
                 size.height());
}

void Canvas::setAspect(QSize ratio)
{
    aspect = ratio;
    update();
}

void Canvas::setCrop(QRect r)
{
    dragging = false;
    crop = r;
    update();
}

void Canvas::showFrame(QImage image)
{
    frame = std::move(image);
    update();
}

void Canvas::setCropping(bool on)
{
    if (dragging)
        crop = initial;
    choosing = on;
    dragging = false;
    setMouseTracking(on);
    setCursor(on ? Qt::CrossCursor : Qt::PointingHandCursor);
    update();
}

QRectF Canvas::picture() const
{
    const QSize visible = choosing || crop.isEmpty() ? source : crop.size();
    const auto size = visible.scaled(width() - 18, height() - 18, Qt::KeepAspectRatio).expandedTo({1, 1});
    return QRectF((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
}

QRectF Canvas::cropBox() const
{
    auto pic = picture();
    if (crop.isEmpty())
        return pic;
    double x = pic.width() / source.width(), y = pic.height() / source.height();
    return QRectF(pic.x() + crop.x() * x, pic.y() + crop.y() * y, crop.width() * x, crop.height() * y);
}

QPoint Canvas::sourcePos(QPoint point) const
{
    // Use image edges [0, width] and [0, height] so dragging to a border keeps every pixel.
    auto pic = picture();
    return {qBound(0, qRound((point.x() - pic.x()) * source.width() / pic.width()), source.width()),
            qBound(0, qRound((point.y() - pic.y()) * source.height() / pic.height()), source.height())};
}

void Canvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::SmoothPixmapTransform | QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#e9ecf0"));
    p.drawRoundedRect(rect(), 10, 10);
    if (frame.isNull()) {
        p.setPen(QColor("#687180"));
        p.drawText(rect(), Qt::AlignCenter, i18n::text("正在载入画面…", "Loading preview…"));
        return;
    }
    QRectF pic = picture(), src = frame.rect();
    if (!choosing && !crop.isEmpty()) {
        double x = double(frame.width()) / source.width(), y = double(frame.height()) / source.height();
        src = {crop.x() * x, crop.y() * y, crop.width() * x, crop.height() * y};
    }
    p.drawImage(pic, frame, src);
    if (!choosing)
        return;

    const auto r = cropBox();
    QPainterPath shade, grid;
    shade.addRect(pic);
    shade.addRect(r);
    p.fillPath(shade, QColor(18, 24, 34, 157));
    for (int i = 1; i < 3; ++i) {
        grid.moveTo(r.x() + i * r.width() / 3, r.top());
        grid.lineTo(r.x() + i * r.width() / 3, r.bottom());
        grid.moveTo(r.left(), r.y() + i * r.height() / 3);
        grid.lineTo(r.right(), r.y() + i * r.height() / 3);
    }
    p.strokePath(grid, QPen(QColor(0, 0, 0, 62), 2));
    p.strokePath(grid, QPen(QColor(255, 255, 255, 190), 1));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#087af5"), 1.8));
    p.drawRect(r);
    p.setBrush(Qt::white);
    for (auto corner : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
        p.drawRoundedRect(QRectF(corner - QPointF(4.5, 4.5), QSizeF(9, 9)), 2.5, 2.5);
}

Qt::Edges Canvas::hit(QPoint point) const
{
    const auto box = cropBox();
    if (!box.adjusted(-9, -9, 9, 9).contains(point))
        return {};
    Qt::Edges result;
    const bool left = point.x() < box.center().x(), top = point.y() < box.center().y();
    if (qAbs(point.x() - (left ? box.left() : box.right())) <= 9)
        result |= left ? Qt::LeftEdge : Qt::RightEdge;
    if (qAbs(point.y() - (top ? box.top() : box.bottom())) <= 9)
        result |= top ? Qt::TopEdge : Qt::BottomEdge;
    if (!aspect.isEmpty() &&
        (!(result & (Qt::LeftEdge | Qt::RightEdge)) || !(result & (Qt::TopEdge | Qt::BottomEdge))))
        return {};
    return result;
}

void Canvas::hover(QPoint point)
{
    auto hitEdges = hit(point);
    if (!hitEdges)
        setCursor(!crop.isEmpty() && cropBox().contains(point) ? Qt::OpenHandCursor : Qt::CrossCursor);
    else if (!(hitEdges & (Qt::LeftEdge | Qt::RightEdge)))
        setCursor(Qt::SizeVerCursor);
    else if (!(hitEdges & (Qt::TopEdge | Qt::BottomEdge)))
        setCursor(Qt::SizeHorCursor);
    else
        setCursor(hitEdges.testFlag(Qt::LeftEdge) == hitEdges.testFlag(Qt::TopEdge) ? Qt::SizeFDiagCursor
                                                                                    : Qt::SizeBDiagCursor);
}

bool Canvas::event(QEvent *e)
{
    if (dragging && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress) &&
        static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
        if (e->type() == QEvent::KeyPress) {
            setCrop(initial);
            hover(mapFromGlobal(QCursor::pos()));
        }
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton)
        return;
    if (!choosing) {
        emit toggle();
        return;
    }
    if (!picture().adjusted(-9, -9, 9, 9).contains(e->pos()))
        return;
    press = e->pos();
    initial = crop;
    dragging = true;
    edges = hit(press);
    moving = !edges && !crop.isEmpty() && cropBox().contains(press);
    anchor = sourcePos(press);
    offset = {};
    if (moving)
        setCursor(Qt::ClosedHandCursor);
    if (edges) {
        // Anchor the opposite corner and preserve where the handle was grabbed.
        const QRectF box = crop.isEmpty() ? QRect(QPoint(), source) : crop;
        const bool left = edges.testFlag(Qt::LeftEdge), top = edges.testFlag(Qt::TopEdge);
        offset = QPointF(left ? box.left() : box.right(), top ? box.top() : box.bottom()).toPoint() - anchor;
        anchor = QPointF(left ? box.right() : box.left(), top ? box.bottom() : box.top()).toPoint();
    }
}

void Canvas::dragTo(QPoint point)
{
    auto end = sourcePos(point);
    if (moving) {
        const auto pt = initial.topLeft() + end - anchor;
        crop.moveTo(qBound(0, pt.x(), source.width() - crop.width()),
                    qBound(0, pt.y(), source.height() - crop.height()));
    } else {
        end += offset;
        if (edges && !(edges & (Qt::LeftEdge | Qt::RightEdge)))
            end.setX(initial.isEmpty() ? source.width() : initial.x() + initial.width());
        if (edges && !(edges & (Qt::TopEdge | Qt::BottomEdge)))
            end.setY(initial.isEmpty() ? source.height() : initial.y() + initial.height());
        const bool left = end.x() < anchor.x(), top = end.y() < anchor.y();
        const QSize extent(left ? anchor.x() : source.width() - anchor.x(),
                           top ? anchor.y() : source.height() - anchor.y());
        const QSize delta(qAbs(end.x() - anchor.x()), qAbs(end.y() - anchor.y()));
        const auto size =
            aspect.isEmpty() ? fitted(delta.boundedTo(extent), {}) : fitted(extent, aspect, delta);
        if (size.width() >= 8 && size.height() >= 8)
            crop = QRect(anchor.x() - (left ? size.width() : 0), anchor.y() - (top ? size.height() : 0),
                         size.width(), size.height());
    }
    update();
}

void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    if (dragging)
        dragTo(e->pos());
    else if (choosing)
        hover(e->pos());
}

void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (!dragging || e->button() != Qt::LeftButton)
        return;
    if (press != e->pos())
        dragTo(e->pos());
    else
        crop = initial;
    dragging = false;
    if (crop.size() == source)
        crop = {};
    hover(e->pos());
    update();
    if (crop != initial)
        emit cropped(crop);
}
