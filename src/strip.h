#pragma once

#include "media.h"
#include <QImage>
#include <QObject>
#include <QThread>

// A bounded set of video tiles and linear audio peaks over the source timeline.
class Strip : public QObject
{
    Q_OBJECT
  public:
    explicit Strip(const Media &media, QObject *parent = nullptr);
    ~Strip() override;

  signals:
    void thumbnails(QVector<QImage> images);
    void peaks(int track, QVector<float> levels);

  private:
    QThread *job = nullptr;
};
