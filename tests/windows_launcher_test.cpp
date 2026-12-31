#include "studio.h"
#include <QAbstractEventDispatcher>
#include <QTemporaryDir>
#include <qt_windows.h>

static QWidget *visiblePicker()
{
    for (auto w : QApplication::topLevelWidgets())
        if (w->isVisible() && w->findChild<QPushButton *>("primary"))
            return w;
    return nullptr;
}

static bool checkDesktop()
{
    Desktop desktop;
    bool record = false, pause = false;
    QObject::connect(&desktop, &Desktop::recordKey, [&] { record = true; });
    QObject::connect(&desktop, &Desktop::pauseKey, [&] { pause = true; });

    // Ignore unrelated event formats, window-specific hotkeys and unknown IDs.
    auto dispatcher = QAbstractEventDispatcher::instance();
    MSG msg{};
    msg.message = WM_HOTKEY;
    msg.wParam = desktop.hasRecordKey ? 1 : 2;
    dispatcher->filterNativeEvent("unrelated", &msg, nullptr);
    msg.hwnd = GetDesktopWindow();
    dispatcher->filterNativeEvent("windows_generic_MSG", &msg, nullptr);
    msg.hwnd = nullptr;
    msg.wParam = 99;
    dispatcher->filterNativeEvent("windows_dispatcher_MSG", &msg, nullptr);
    if (record || pause)
        return false;

    // Either shortcut may already be in use by another application.
    PostThreadMessageW(GetCurrentThreadId(), WM_HOTKEY, 1, 0);
    QApplication::processEvents();
    if (record != desktop.hasRecordKey || pause)
        return false;
    record = false;
    PostThreadMessageW(GetCurrentThreadId(), WM_HOTKEY, 2, 0);
    QApplication::processEvents();
    if (record || pause != desktop.hasPauseKey)
        return false;

    QRect selected;
    int callbacks = 0;
    auto onArea = [&](QRect rect) {
        ++callbacks;
        selected = rect;
    };
    Desktop::pickArea(onArea);
    QApplication::processEvents();
    auto overlay = visiblePicker();
    if (!overlay || !overlay->windowHandle() || !overlay->windowHandle()->screen())
        return false;
    auto screen = overlay->windowHandle()->screen();
    const QPoint from(40, 50), to(199, 149);
    QMouseEvent down(QEvent::MouseButtonPress, from, overlay->mapToGlobal(from), Qt::LeftButton,
                     Qt::LeftButton, Qt::NoModifier);
    QMouseEvent up(QEvent::MouseButtonRelease, to, overlay->mapToGlobal(to), Qt::LeftButton, Qt::NoButton,
                   Qt::NoModifier);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(overlay, &down);
    QApplication::sendEvent(overlay, &up);
    QApplication::sendEvent(overlay, &enter);
    const qreal ratio = screen->devicePixelRatio();
    const QRect expected(Desktop::pixels(screen).topLeft() + from * ratio,
                         QSize(qRound(160 * ratio) & ~1, qRound(100 * ratio) & ~1));
    if (callbacks != 1 || selected != expected || visiblePicker()) {
        qCritical() << "Area selection mismatch" << selected << expected;
        return false;
    }

    // Exercise the Alt+F4 close path without sending keystrokes to the desktop.
    Desktop::pickArea(onArea);
    QApplication::processEvents();
    overlay = visiblePicker();
    return overlay && overlay->close() && callbacks == 2 && selected.isEmpty() && !visiblePicker();
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir settings;
    if (!settings.isValid())
        return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    app.setOrganizationName("KieY-RC");
    app.setApplicationName("launcher-test");
    if (!checkDesktop())
        return 1;
    Studio studio;
    studio.show();
    auto go = studio.findChild<QPushButton *>("record");
    auto language = studio.findChild<QPushButton *>("language");
    auto devices = studio.findChild<QPushButton *>("refreshAudio");
    if (!go || !language || !devices)
        return 1;
    QElapsedTimer timer;
    timer.start();
    while (!devices->isEnabled() && timer.elapsed() < 5000)
        app.processEvents(QEventLoop::AllEvents, 20);
    if (!go->isEnabled() || studio.findChildren<QPushButton *>("mode").size() != 3)
        return 1;
    language->click();
    if (go->text().trimmed() != "Start recording")
        return 1;
    go->click();
    if (language->isEnabled() || !go->text().contains("Cancel"))
        return 1;
    go->click();
    return language->isEnabled() && go->text().trimmed() == "Start recording" ? 0 : 1;
}
