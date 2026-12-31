#pragma once

#include "pipe.h"
#include <QSemaphore>
#include <QStringList>
#include <QThread>
#include <functional>
#include <memory>
#include <vector>

struct Capture;

struct CaptureFormat {
    QString type;
    int rate = 0, channels = 0, stride = 0;
};

// Each worker owns its WASAPI client and pipe, even during a slow driver shutdown.
class CaptureTrack final : public QThread
{
    Q_OBJECT
  public:
    CaptureTrack(const QString &id, bool monitor) : id(id), monitor(monitor) {}

    MediaPipe pipe{PIPE_ACCESS_OUTBOUND};
    CaptureFormat format;
    void begin(qint64 timestamp);
    void cancel();

  signals:
    void initialized();
    void failed(QString reason);

  private:
    const QString id;
    const bool monitor;
    QSemaphore startGate;
    qint64 origin = 0;
    void run() override;
};

class WindowsCapture : public QObject
{
  public:
    ~WindowsCapture() override;
    void prepare(const Capture &capture, std::function<void()> ready, std::function<void(QString)> failed);
    QString inputs(const Capture &capture, QStringList &args, int &tracks, QString &filter);

  private:
    int opening = 0;
    std::vector<std::unique_ptr<CaptureTrack>> streams;
};
