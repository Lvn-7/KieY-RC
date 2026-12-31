#pragma once

#include <QProcess>
#include <QRect>
#include <QTemporaryDir>
#include <QTimer>
#include <QVector>
#include <memory>

#ifdef Q_OS_WIN
class WindowsCapture;
#endif

struct AudioSource {
    QString id;
    QString name;
    bool monitor;
    bool preferred;
};

struct Capture {
    QRect rect; // Native screen pixels. Only the size is used for a window.
    quintptr window = 0;
    int fps = 30;
    QString system;
    QString mic;
    bool cursor = true;
    bool hardware = true;
    QString path; // New MKV file
};

class Recorder : public QObject
{
    Q_OBJECT
  public:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;
    static QVector<AudioSource> sources();
    bool busy() const { return state != Idle; }
    bool isPaused() const { return state == Paused; }

    void start(const Capture &options);
    void pause();
    void resume();
    void stop();

  signals:
    void started();
    void paused();
    void resumed();
    void canceled();
    void finished(QString path);
    void failed(QString message);

  private:
    enum State { Idle, Preparing, Capturing, Pausing, Paused, Stopping, Joining } state = Idle;
    Capture capture;
#ifdef Q_OS_WIN
    std::unique_ptr<WindowsCapture> winAudio;
    QString captureError;
#endif
    QProcess process;
    QTimer deadline;
    std::unique_ptr<QTemporaryDir> directory;
    QByteArray errors;
    int segments = 0;
    bool hasFrames = false;

    void recordSegment();
    void startEncoder();
    void endSegment();
    void onExit(int code, QProcess::ExitStatus status);
    void combine();
    void publish(const QString &file);
    void fail(QString reason);
};
