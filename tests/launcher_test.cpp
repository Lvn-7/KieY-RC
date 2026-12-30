#include "i18n.h"
#include "studio.h"

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            qCritical() << #condition;                                                                       \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

static QComboBox *waitForSource(Studio &studio, const QString &id)
{
    QElapsedTimer deadline;
    deadline.start();
    while (deadline.elapsed() < 2000) {
        QApplication::processEvents();
        for (auto box : studio.findChildren<QComboBox *>())
            if (box->isEnabled() && box->findData(id) >= 0)
                return box;
        QThread::msleep(5);
    }
    return nullptr;
}

static int checkLauncher(QApplication &app)
{
    QSettings().setValue("lastArea", QRect(10, 15, 320, 180));
    Studio studio;
    studio.show();
    app.processEvents();

    auto language = studio.findChild<QPushButton *>("language");
    CHECK(language && language->isVisible() && language->text().trimmed() == "English");
    auto file = studio.findChild<QPushButton *>("openEditor");
    auto refresh = studio.findChild<QPushButton *>("refreshAudio");
    auto cursor = studio.findChild<QAbstractButton *>("cursorSwitch");
    auto timer = studio.findChild<QAbstractButton *>("countdownSwitch");
    auto record = studio.findChild<QPushButton *>("record");
    CHECK(file && file->text().trimmed() == "打开视频进入剪辑");
    CHECK(refresh && cursor && timer && record);
    for (QAbstractButton *button : QList<QAbstractButton *>{file, refresh, cursor, timer, record})
        CHECK(button->isVisible());
    for (auto button : studio.findChildren<QAbstractButton *>())
        CHECK(button->toolTip() != "录制设置");
    for (auto label : studio.findChildren<QLabel *>())
        CHECK(!label->text().contains("Ctrl + Alt + R"));

    const auto bounds = [&studio](QWidget *w) { return QRect(w->mapTo(&studio, QPoint()), w->size()); };
    auto fps = studio.findChild<QSpinBox *>();
    const auto modes = studio.findChildren<QPushButton *>("mode");
    CHECK(fps && modes.size() == 3);
    for (auto mode : modes) {
        CHECK(bounds(mode).right() < bounds(cursor).left());
        CHECK(bounds(mode).top() == bounds(modes.first()).top());
        CHECK(qAbs(mode->width() - modes.first()->width()) <= 1);
    }
    CHECK(bounds(fps).bottom() < bounds(cursor).top());
    CHECK(bounds(cursor).bottom() < bounds(timer).top());
    CHECK(bounds(timer).bottom() < bounds(record).top());
    CHECK(bounds(cursor).right() == bounds(timer).right());
    CHECK(bounds(refresh).right() < bounds(record).left());
    CHECK(qAbs(bounds(record).center().y() - bounds(refresh).center().y()) <= 1);
    const auto recordBounds = bounds(record);

    for (auto button : {cursor, timer}) {
        const auto key = button == cursor ? "cursor" : "countdown";
        CHECK(button->isChecked());
        button->click();
        CHECK(!button->isChecked() && !QSettings().value(key, true).toBool());
        button->click();
        CHECK(button->isChecked() && QSettings().value(key, false).toBool());
    }

    auto monitor = waitForSource(studio, "test.monitor");
    CHECK(monitor && monitor->currentData().toString().isEmpty());
    monitor->setCurrentIndex(monitor->findData("test.monitor"));
    qputenv("TEST_MIC", "connected");
    refresh->click();
    auto mic = waitForSource(studio, "test-mic");
    CHECK(mic && mic != monitor && mic->currentData().toString().isEmpty());
    CHECK(monitor->currentData().toString() == "test.monitor");
    mic->setCurrentIndex(mic->findData("test-mic"));
    app.processEvents();
    CHECK(mic->currentText().startsWith("USB Studio"));
    CHECK(mic->toolTip() == mic->currentText());
    CHECK(mic->currentData(Qt::ToolTipRole).toString() == "默认 · " + mic->currentText());
    CHECK(bounds(mic).right() < bounds(refresh).left());
    CHECK(bounds(record) == recordBounds);

    auto previous = studio.findChild<QPushButton *>("lastArea");
    auto details = studio.findChild<QPushButton *>("sourceDetails");
    CHECK(previous && details);
    if (app.platformName() == "xcb")
        previous->click();
    fps->setValue(48);
    cursor->click();
    language->click();
    app.processEvents();
    CHECK(language->text().trimmed() == "简体中文" && QSettings().value("language") == "en");
    CHECK(file->text() == "Open video to edit" && refresh->toolTip() == "Refresh audio devices");
    CHECK(!cursor->isChecked() && cursor->text() == "Show cursor" && fps->value() == 48);
    CHECK(monitor->currentData() == "test.monitor" && mic->currentData() == "test-mic");
    CHECK(monitor->itemText(0) == "Off" && mic->accessibleName() == "Microphone");
    CHECK(mic->currentData(Qt::ToolTipRole).toString() == "Default · " + mic->currentText());
    CHECK(bounds(language).right() < bounds(file).left());
    CHECK(language->width() >= language->sizeHint().width());
    CHECK(file->width() >= file->sizeHint().width());
    CHECK(bounds(record) == recordBounds);
    if (app.platformName() == "xcb") {
        CHECK(details->toolTip().contains("Position 10, 15") && details->text().contains("320 × 180"));
        CHECK(record->isEnabled() && record->text().trimmed() == "Start recording");
        record->click();
        app.processEvents();
        CHECK(bounds(record) == recordBounds);
        CHECK(!language->isEnabled() && record->text().contains("Cancel"));
        CHECK(!file->isEnabled() && !refresh->isEnabled() && !cursor->isEnabled() && !timer->isEnabled());
        record->click();
        CHECK(language->isEnabled() && record->text().trimmed() == "Start recording");
        CHECK(file->isEnabled() && refresh->isEnabled() && cursor->isEnabled() && timer->isEnabled());
    } else {
        CHECK(!record->isEnabled() && record->text() == "Requires Xorg");
    }
    return 0;
}

int main(int argc, char **argv)
{
    // Only CTest's xvfb-run wrapper opts into X11. A direct run stays offscreen.
    QTemporaryDir sandbox;
    CHECK(sandbox.isValid());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("XDG_SESSION_TYPE", "x11");
    for (auto key : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "PATH"})
        qputenv(key, sandbox.path().toUtf8());

    QFile pactl(sandbox.filePath("pactl"));
    CHECK(pactl.open(QIODevice::WriteOnly));
    pactl.write(R"sh(#!/bin/sh
if [ "$3" = info ]; then echo '{"default_source_name":"test-mic"}'
elif [ "$TEST_MIC" = connected ]; then
    echo '[{"name":"test.monitor"},{"name":"test-mic","description":"USB Studio Microphone & Digital Audio Interface (Analog Stereo)"}]'
else echo '[{"name":"test.monitor"}]'; fi
)sh");
    pactl.close();
    CHECK(pactl.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    qunsetenv("TEST_MIC");

    QApplication app(argc, argv);
    app.setOrganizationName("KieY-RC");
    app.setApplicationName("launcher-test");
    QFile sheet(":/style.qss");
    CHECK(sheet.open(QIODevice::ReadOnly));
    app.setStyleSheet(QString::fromUtf8(sheet.readAll()));
    CHECK(checkLauncher(app) == 0);
    i18n::setEnglish(false);
    Studio restored;
    restored.show();
    auto language = restored.findChild<QPushButton *>("language");
    auto file = restored.findChild<QPushButton *>("openEditor");
    CHECK(language && file && file->text() == "Open video to edit");
    language->click();
    auto mic = waitForSource(restored, "test-mic");
    CHECK(mic && mic->itemText(0) == "关闭");
    CHECK(file->text() == "打开视频进入剪辑" && QSettings().value("language") == "zh_CN");
    return 0;
}
