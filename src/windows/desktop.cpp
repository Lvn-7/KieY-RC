#include "desktop.h"
#include <QAbstractNativeEventFilter>
#include <qt_windows.h>

#include <dwmapi.h>

struct Desktop::Connection : QAbstractNativeEventFilter {
    Desktop *owner;
    explicit Connection(Desktop *d) : owner(d) {}
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEventFilter(const QByteArray &type, void *event, qintptr *result) override
#else
    bool nativeEventFilter(const QByteArray &type, void *event, long *result) override
#endif
    {
        // Qt also delivers thread messages before DispatchMessage in its generic filter.
        if (type != "windows_generic_MSG" && type != "windows_dispatcher_MSG")
            return false;
        const auto msg = static_cast<const MSG *>(event);
        if (msg->message != WM_HOTKEY || msg->hwnd)
            return false;
        if (msg->wParam == 1 && owner->hasRecordKey)
            emit owner->recordKey();
        else if (msg->wParam == 2 && owner->hasPauseKey)
            emit owner->pauseKey();
        else
            return false;
        if (result)
            *result = 0;
        return true;
    }
};

Desktop::Desktop(QObject *parent) : QObject(parent), x(new Connection(this))
{
    if (!available())
        return;
    const UINT modifiers = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
    hasRecordKey = RegisterHotKey(nullptr, 1, modifiers, 'R');
    hasPauseKey = RegisterHotKey(nullptr, 2, modifiers, 'P');
    qApp->installNativeEventFilter(x.get());
}

Desktop::~Desktop()
{
    if (qApp)
        qApp->removeNativeEventFilter(x.get());
    if (hasRecordKey)
        UnregisterHotKey(nullptr, 1);
    if (hasPauseKey)
        UnregisterHotKey(nullptr, 2);
}

bool Desktop::available() const
{
    return QGuiApplication::platformName() == "windows";
}
bool Desktop::hasWindowManager() const
{
    return true;
}

QRect Desktop::pixels(QScreen *screen)
{
    // Windows keeps the monitor origin in physical pixels. Query the native
    // extent directly, since Qt rounds logical screen sizes at fractional DPI.
    const QPoint origin = screen->geometry().topLeft();
    if (QGuiApplication::platformName() == "windows") {
        const auto monitor = MonitorFromPoint({origin.x(), origin.y()}, MONITOR_DEFAULTTONULL);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            const RECT &r = info.rcMonitor;
            return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
        }
    }
    return QRect(origin, screen->size() * screen->devicePixelRatio());
}

QVector<WindowInfo> Desktop::windows() const
{
    QVector<WindowInfo> result;
    if (!available())
        return result;
    EnumWindows(
        [](HWND window, LPARAM context) -> BOOL {
            DWORD pid = 0, cloaked = 0;
            if (!GetWindowThreadProcessId(window, &pid) || pid == GetCurrentProcessId() ||
                !IsWindowVisible(window) || IsIconic(window) || window == GetShellWindow() ||
                (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                return TRUE;
            if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
                return TRUE;
            RECT rect{};
            POINT origin{};
            wchar_t title[1024]{};
            if (!GetClientRect(window, &rect) || !ClientToScreen(window, &origin) || rect.right < 16 ||
                rect.bottom < 16 || !GetWindowTextW(window, title, 1024))
                return TRUE;
            auto &list = *reinterpret_cast<QVector<WindowInfo> *>(context);
            list.append({reinterpret_cast<quintptr>(window), QString::fromWCharArray(title),
                         QRect(origin.x, origin.y, rect.right, rect.bottom)});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
}
