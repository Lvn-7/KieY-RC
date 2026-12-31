#pragma once

#include <QtWidgets>

struct WindowInfo {
    quintptr id;
    QString title;
    QRect rect;
};

class Desktop : public QObject
{
    Q_OBJECT
  public:
    explicit Desktop(QObject *parent = nullptr);
    ~Desktop() override;
    bool hasRecordKey = false;
    bool hasPauseKey = false;
    bool available() const;
    bool hasWindowManager() const;
    QVector<WindowInfo> windows() const;
    static QRect pixels(QScreen *screen);
    static void pickArea(std::function<void(QRect)> callback);
  signals:
    void recordKey();
    void pauseKey();

  private:
    struct Connection;
    std::unique_ptr<Connection> x;
};
