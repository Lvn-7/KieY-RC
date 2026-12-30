#pragma once

#include <QtWidgets>

class Canvas : public QWidget
{
    Q_OBJECT
  public:
    explicit Canvas(QSize size);
    // Empty crop means the entire source. An empty ratio unlocks all four edges.
    static QRect fitAspect(QSize source, QSize ratio);
    void setAspect(QSize ratio);
    void setCrop(QRect r);
    void showFrame(QImage image);
    void setCropping(bool on);

  signals:
    void cropped(QRect r);
    void toggle();

  private:
    QSize source, aspect;
    QImage frame;
    QRect crop, initial;
    bool choosing = false, dragging = false, moving = false;
    QPoint anchor, press, offset;
    Qt::Edges edges;

    QRectF picture() const;
    QRectF cropBox() const;
    QPoint sourcePos(QPoint point) const;
    Qt::Edges hit(QPoint point) const;
    void hover(QPoint point);
    void dragTo(QPoint point);
    bool event(QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
};
