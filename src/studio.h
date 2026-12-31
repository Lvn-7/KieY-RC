#pragma once
#include "desktop.h"
#include "recorder.h"

class DeviceBox;

class Studio : public QWidget
{
    Q_OBJECT
  public:
    Studio();
    ~Studio() override;
    void open(QString file, bool recording = false);

  protected:
    void closeEvent(QCloseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;

  private:
    Desktop desktop;
    Recorder recorder;
    QSettings settings;
    QPoint dragOffset;
    QRect area, last;
    QString sourceName;
    quintptr windowId = 0;
    int mode = 0;
    QButtonGroup *modes;
    QPushButton *go, *details, *pauseButton, *refresh;
    QLabel *clock;
    QWidget *controls;
    QVector<QWidget *> lockable;
    DeviceBox *systemAudio, *mic;
    QSpinBox *fps;
    QElapsedTimer elapsed;
    qint64 prior = 0;
    QTimer countdown;
    int remaining = 0;
    bool pending = false;

    void selectMode(int index);
    void select(int index, QRect rect, QString name = {}, quintptr id = 0);
    void updateDetails();
    void updateRecordButton();
    void audioDevices();
    void begin();
    void startCapture();
    void pause();
    void idle();
    void showControls();
};
