#pragma once

#include <QProcess>
#include <QRect>
#include <QTemporaryDir>
#include <QTimer>
#include <QVector>
#include <memory>

struct AudioSource {
    QString id;
    QString name;
    bool monitor;
    bool preferred;
};

struct Capture {
    QRect rect; // Native X11 pixels. Only the size is used for a window.
    quint32 window = 0;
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
    void finished(QString path);
    void failed(QString message);

  private:
    enum State { Idle, Capturing, Pausing, Paused, Stopping, Joining } state = Idle;
    Capture capture;
    QProcess process;
    QTimer deadline;
    std::unique_ptr<QTemporaryDir> directory;
    QByteArray errors;
    int segments = 0;
    bool hasFrames = false;

    void recordSegment();
    void endSegment();
    void onExit(int code, QProcess::ExitStatus status);
    void combine();
    void publish(const QString &file);
    void fail(QString reason);
};
