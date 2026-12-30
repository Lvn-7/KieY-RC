#pragma once

#include "media.h"
#include <QImage>
#include <QObject>
#include <QThread>
#include <atomic>

// Positions are in source seconds, even when cutting or changing speed.
// Frames cover the full image so the canvas can edit the crop interactively.
class Player : public QObject
{
    Q_OBJECT
  public:
    explicit Player(QObject *parent = nullptr);
    ~Player() override;

    void load(const Media &media);
    void setEdit(const Edit &edit);
    void seek(double sourceSeconds);
    void play();
    void pause();
    bool playing() const { return running; }
    double position() const { return cursor; }

  signals:
    void frame(QImage image);
    void positionChanged(double seconds);
    void playingChanged(bool playing);
    void failed(QString message);

  private:
    void decode();
    void stopJob();

    Media media;
    Edit edit;
    double cursor = 0;
    bool running = false;
    bool seeking = false;
    bool seekAgain = false;

    QThread decoderThread;
    QObject *worker;
    std::atomic<unsigned> generation{0};
    std::atomic<bool> pendingFrame{false};
};
