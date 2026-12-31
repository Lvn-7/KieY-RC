#pragma once

#include "media.h"
#include <QProcess>
#include <QTemporaryFile>
#include <memory>

Media probeMedia(const QString &path, QString *error = nullptr);

struct Output {
    static bool validFileName(const QString &name);
    QString path;
    bool gif = false;
    QSize size;
    int fps = 30;
    int crf = 20;
    bool audio = true;
    int colors = 256;
    bool loop = true;
    int targetMB = 0; // Decimal megabytes. Zero leaves compression at the selected quality.
};

class Exporter : public QObject
{
    Q_OBJECT
  public:
    explicit Exporter(QObject *parent = nullptr);
    ~Exporter() override;
    // Caller confirms any overwrite before starting.
    void start(const Media &, const Edit &, const Output &);
    void cancel();
    bool busy() const { return bool(target_); }

  signals:
    void progress(int percent);
    void finished(QString path);
    void failed(QString message);
    void canceled();

  private:
    struct GifJob;
    void renderGif();
    void complete(bool ok);
    QProcess process_;
    std::unique_ptr<QTemporaryFile> target_;
    std::unique_ptr<GifJob> gif_;
    QString destination_;
    double duration_ = 0;
    bool canceling_ = false;
};
