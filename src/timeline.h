#pragma once
#include "edits.h"
#include <QtWidgets>

class Timeline : public QWidget
{
    Q_OBJECT
  public:
    explicit Timeline(const Media &media);
    void setEdit(const Edit &edit);
    void setPosition(double projectTime);
    void select(edits::Clip clip);
    void setZoom(int level);
    void cancelDrag();
    QRect clipRect(edits::Clip id) const;

  signals:
    void scrub(double projectTime, edits::Clip clip);
    void adjusted(edits::Clip id, Span span);
    void menuRequested(QPoint globalPos);
    void volumeChanged(int track, double value);
    void zoomChanged(int level);

  private:
    Media media;
    Edit edit;
    edits::Clip selected;
    QVector<Span> lanes[3];
    QVector<QImage> tiles;
    QVector<float> peaks[2];
    QPushButton *levels[2] = {};
    QScrollBar *scroll;
    int zoom = 0;
    double position = 0, videoDuration = 1, extent = 1;
    enum Drag { Idle, Seek, Left, Right, Move } drag = Idle;
    QPoint press;
    Span preview;
    int trackAt(int y) const;
    int viewportWidth() const;
    double scale() const;
    int xAt(double seconds) const;
    double timeAt(int x) const;
    QRect laneRect(int track) const;
    Drag edgeAt(QPoint point) const;
    void updateScale();
    void seekAt(int x, int track);
    void volumeMenu(int track);
    void drawClip(QPainter &, edits::Clip, Span, QRect, bool active, bool mic);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
};
