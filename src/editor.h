#pragma once

#include "canvas.h"
#include "player.h"
#include "timeline.h"

class Editor : public QMainWindow
{
    Q_OBJECT
  public:
    Editor(Media source, bool recording);
    const Edit &currentEdit() const { return edit; }

  protected:
    void closeEvent(QCloseEvent *) override;

  private:
    struct Snapshot {
        Edit edit;
        edits::Clip selected;
        double time;
        int aspect, revision;
    };
    Media media;
    bool recording;
    Player player;
    Canvas *canvas;
    Timeline *timeline;
    QPushButton *undo, *redo, *cropMode, *resetCrop, *split, *remove, *trim, *detach, *reveal;
    QLabel *position, *clipName, *clipTime, *cropSize, *notice;
    QSlider *rate;
    QComboBox *speed;
    QSpinBox *gain;
    QWidget *gainControl;
    QButtonGroup *ratios;
    Edit edit;
    edits::Clip selected;
    QVector<Snapshot> history, future;
    int aspect = 0, revision = 0, savedRevision = 0, nextRevision = 0;
    double cursor = 0;
    QString lastOutput;

    Snapshot snapshot() const;
    void restore(QVector<Snapshot> &from, QVector<Snapshot> &to);
    void apply(Edit next, edits::Clip clip, double time, int ratio = -1);
    void refresh();
    void showSelection();
    void displayTime(double time);
    void seek(double time, edits::Clip clip);
    void step(int direction);
    void splitClip();
    void deleteClip();
    void changeSpeed(double value);
    void adjustClip(edits::Clip id, Span s);
    void clipMenu(const QPoint &where, bool trimOnly);
    void showOutput();
    void toggle();
    QWidget *sidebar();
    QWidget *tracks();
};
