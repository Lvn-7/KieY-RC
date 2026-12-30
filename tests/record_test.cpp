#include "recorder.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (QStandardPaths::findExecutable("Xvfb").isEmpty()) {
        qInfo("Xvfb not installed, skipping virtual display capture");
        return 77;
    }

    // Ask Xvfb to allocate an unused display. Never use the user's desktop.
    QProcess display;
    display.start("Xvfb", {"-displayfd", "1", "-screen", "0", "640x480x24", "-nolisten", "tcp", "-noreset"});
    bool valid = false;
    if (display.waitForReadyRead(5000)) {
        const int number = display.readLine().trimmed().toInt(&valid);
        if (valid) {
            qputenv("DISPLAY", ":" + QByteArray::number(number));
            qputenv("XDG_SESSION_TYPE", "x11");
        }
    }
    QTemporaryDir dir;
    if (!valid || !dir.isValid()) {
        qCritical() << "Xvfb or temporary directory unavailable" << display.readAllStandardError();
        return 1;
    }

    Recorder recorder;
    Capture c;
    c.rect = {20, 30, 321, 181};
    c.fps = 20;
    c.hardware = false;
    c.path = dir.filePath("测试 录制.mkv");
    QString events;
    QObject::connect(&recorder, &Recorder::started, [&] {
        events += "start ";
        QTimer::singleShot(350, &recorder, &Recorder::pause);
    });
    QObject::connect(&recorder, &Recorder::paused, [&] {
        if (recorder.busy() && recorder.isPaused())
            events += "pause ";
        QTimer::singleShot(100, &recorder, &Recorder::resume);
    });
    QObject::connect(&recorder, &Recorder::resumed, [&] {
        events += "resume ";
        QTimer::singleShot(350, &recorder, &Recorder::stop);
    });
    QObject::connect(&recorder, &Recorder::finished, [&](const QString &path) {
        if (path == c.path && !recorder.busy())
            events += "finish";
        app.quit();
    });
    QObject::connect(&recorder, &Recorder::failed, [&](const QString &reason) {
        qCritical().noquote() << reason;
        app.exit(1);
    });
    QTimer::singleShot(10000, &app, [&] { app.exit(1); });
    QTimer::singleShot(0, &app, [&] { recorder.start(c); });
    const int status = app.exec();
    display.terminate();
    display.waitForFinished();
    if (status || events != "start pause resume finish") {
        qCritical() << "Unexpected recording lifecycle" << events;
        return 1;
    }

    QProcess probe;
    probe.start("ffprobe", {"-v", "error", "-of", "json", "-count_frames", "-show_streams", c.path});
    if (!probe.waitForFinished(5000) || probe.exitCode())
        return 1;
    const auto streams = QJsonDocument::fromJson(probe.readAllStandardOutput()).object()["streams"].toArray();
    const auto video = streams.at(0).toObject();
    if (streams.size() != 1 || video["codec_name"] != "h264" || video["width"].toInt() != 322 ||
        video["height"].toInt() != 182 || video["nb_read_frames"].toString().toInt() < 12) {
        qCritical() << "Unexpected recorded streams" << streams;
        return 1;
    }
    return 0;
}
