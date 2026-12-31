#include "desktop.h"
#include "i18n.h"
#include "ui.h"
#ifndef Q_OS_WIN
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

struct Desktop::Connection {
    Display *display = nullptr;
    Window root = 0;
    int record = 0;
    int pause = 0;
    QSet<unsigned> down;
};
#endif

namespace
{
#ifndef Q_OS_WIN
// Xlib reports failed key grabs and stale window handles asynchronously.
bool xFailed = false;
struct CheckedRequest {
    XErrorHandler previous;
    Display *display;
    explicit CheckedRequest(Display *d) : display(d)
    {
        xFailed = false;
        previous = XSetErrorHandler([](Display *, XErrorEvent *) {
            xFailed = true;
            return 0;
        });
    }
    ~CheckedRequest()
    {
        XSync(display, False);
        XSetErrorHandler(previous);
    }
};

bool grab(Display *d, Window root, int key)
{
    if (!key)
        return false;
    CheckedRequest guard(d);
    for (int extra : {0, LockMask, Mod2Mask, LockMask | Mod2Mask})
        XGrabKey(d, key, ControlMask | Mod1Mask | extra, root, False, GrabModeAsync, GrabModeAsync);
    XSync(d, False);
    if (xFailed)
        XUngrabKey(d, key, AnyModifier, root);
    return !xFailed;
}

#endif
class Picker : public QWidget
{
  public:
    explicit Picker(QScreen *screen)
        : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::BypassWindowManagerHint),
          bounds(Desktop::pixels(screen)), still(screen->grabWindow(0))
    {
        setGeometry(screen->geometry());
        setCursor(Qt::CrossCursor);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        auto bar = ui::panel();
        bar->setParent(this);
        controls = bar;
        auto line = ui::row(6);
        line->setContentsMargins(8, 6, 8, 6);
        bar->setLayout(line);
        value = ui::label({}, "strong");
        line->addWidget(value);
        auto ratio = new QComboBox;
        ratio->addItems({i18n::text("自由", "Free"), "16:9", "4:3", "1:1"});
        line->addWidget(ratio);
        connect(ratio, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) {
            aspect = QVector<double>{0, 16. / 9, 4. / 3, 1}.at(i);
            if (aspect > 0 && area.isValid()) {
                int w = qMin(area.width(), qRound(area.height() * aspect));
                area.setSize({w, qRound(w / aspect)});
                refresh();
            }
        });
        auto cancel = ui::tool("close", i18n::text("取消 (Esc)", "Cancel (Esc)"));
        auto save = ui::button(i18n::text("确定", "Confirm"), "primary");
        line->addWidget(cancel);
        line->addWidget(save);
        connect(save, &QPushButton::clicked, this, [this] { confirm(); });
        connect(cancel, &QPushButton::clicked, this, [this] { finish({}); });
        bar->hide();
    }
    std::function<void(QRect)> finish;
    void reset()
    {
        area = {};
        controls->hide();
        update();
    }
    std::function<void()> activate;

  private:
    QRect bounds, area, old;
    QPixmap still;
    QWidget *controls;
    QLabel *value;
    QPoint anchor;
    double aspect = 0;
    bool moving = false;
    bool dragging = false;
    QRect selected() const
    {
#ifdef Q_OS_WIN
        // Use the overlay's own DPI. Pin the far edges to the monitor bounds
        // so a rounded logical size cannot extend the capture onto another display.
        const qreal scale = devicePixelRatioF();
        const QPoint pos = area.topLeft() * scale;
        const QSize scaled = area.size() * scale;
        const int w = area.right() == width() - 1 ? bounds.width() - pos.x() : scaled.width();
        const int h = area.bottom() == height() - 1 ? bounds.height() - pos.y() : scaled.height();
        return QRect(bounds.topLeft() + pos, QSize(w & ~1, h & ~1)).intersected(bounds);
#else
        const double scale = double(bounds.width()) / width();
        return QRect(bounds.topLeft() + QPoint(qRound(area.x() * scale), qRound(area.y() * scale)),
                     QSize(qRound(area.width() * scale) & ~1, qRound(area.height() * scale) & ~1))
            .intersected(bounds);
#endif
    }
    void confirm()
    {
        auto r = selected();
        if (r.width() >= 16 && r.height() >= 16)
            finish(r);
    }
    void refresh()
    {
        value->setText(ui::pixels(selected().size()));
        controls->adjustSize();
        int y = area.bottom() + 12;
        if (y + controls->height() > height())
            y = qMax(0, area.top() - controls->height() - 12);
        controls->move(
            qBound(0, area.center().x() - controls->width() / 2, qMax(0, width() - controls->width())), y);
        controls->setVisible(!dragging && area.width() >= 16 && area.height() >= 16);
        update();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.drawPixmap(rect(), still);
        p.fillRect(rect(), QColor(7, 8, 17, 145));
        if (area.isValid()) {
            p.save();
            p.setClipRect(area);
            p.drawPixmap(rect(), still);
            p.restore();
            p.setPen(QPen(QColor("#087af5"), 2));
            p.drawRect(area);
            p.setBrush(Qt::white);
            for (auto point : {area.topLeft(), area.topRight(), area.bottomLeft(), area.bottomRight()})
                p.drawRect(QRect(point - QPoint(4, 4), QSize(8, 8)));
        }
        if (area.isEmpty() || dragging) {
            const auto msg = area.isEmpty()
                ? i18n::text("拖动框选录制范围    ·    方向键微调    ·    Enter 确定    ·    Esc 取消",
                             "Drag to select   ·   Arrows to move   ·   Enter to confirm   ·   Esc to cancel")
                : ui::pixels(selected().size());
            const int flags = Qt::AlignCenter | Qt::TextWordWrap;
            QRect r = fontMetrics().boundingRect(rect().adjusted(30, 0, -30, 0), flags, msg);
            r.moveCenter({width() / 2, qMax(46, r.height() / 2 + 20)});
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#1c1c28"));
            p.drawRoundedRect(r.adjusted(-18, -12, 18, 12), 11, 11);
            p.setPen(Qt::white);
            p.drawText(r, flags, msg);
        }
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            finish({});
            return;
        }
        activate();
        setFocus();
        controls->hide();
        old = area;
        anchor = e->pos();
        dragging = true;
        moving = area.contains(anchor);
        for (auto corner : {area.topLeft(), area.bottomLeft(), area.topRight(), area.bottomRight()}) {
            if (area.isValid() && (corner - anchor).manhattanLength() <= 14) {
                moving = false;
                anchor = area.topLeft() + area.bottomRight() - corner;
                return;
            }
        }
        if (!moving)
            area = {};
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (!dragging) {
            setCursor(area.contains(e->pos()) ? Qt::SizeAllCursor : Qt::CrossCursor);
            return;
        }
        if (moving) {
            QPoint a = old.topLeft() + e->pos() - anchor;
            area.moveTo(qBound(0, a.x(), width() - area.width()), qBound(0, a.y(), height() - area.height()));
        } else {
            QPoint b(qBound(0, e->pos().x(), width() - 1), qBound(0, e->pos().y(), height() - 1));
            if (aspect > 0) {
                int w = qMin(qAbs(b.x() - anchor.x()), qRound(qAbs(b.y() - anchor.y()) * aspect));
                b = anchor +
                    QPoint((b.x() < anchor.x() ? -w : w), (b.y() < anchor.y() ? -1 : 1) * qRound(w / aspect));
            }
            area = QRect(anchor, b).normalized().intersected(rect());
        }
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (!dragging)
            return;
        mouseMoveEvent(e);
        dragging = false;
        if (area.width() < 16 || area.height() < 16)
            area = {};
        refresh();
    }
    void mouseDoubleClickEvent(QMouseEvent *) override { confirm(); }
#ifdef Q_OS_WIN
    void closeEvent(QCloseEvent *event) override
    {
        // Alt+F4 must restore the hidden launcher and dismiss all screen overlays.
        event->accept();
        finish({});
    }
#endif
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape) {
            finish({});
            return;
        }
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            confirm();
            return;
        }
        if (area.isEmpty())
            return;
        int dx = (e->key() == Qt::Key_Right) - (e->key() == Qt::Key_Left);
        int dy = (e->key() == Qt::Key_Down) - (e->key() == Qt::Key_Up);
        if (e->modifiers() & Qt::ShiftModifier) {
            QRect next = area.adjusted(0, 0, dx, dy);
            if (next.width() >= 16 && next.height() >= 16 && rect().contains(next))
                area = next;
        } else if (rect().contains(area.translated(dx, dy)))
            area.translate(dx, dy);
        refresh();
    }
};
} // namespace

#ifndef Q_OS_WIN
Desktop::Desktop(QObject *parent) : QObject(parent), x(new Connection)
{
    if (QGuiApplication::platformName() != "xcb" || qgetenv("XDG_SESSION_TYPE") == "wayland")
        return;
    auto d = x->display = XOpenDisplay(nullptr);
    if (!d)
        return;
    x->root = DefaultRootWindow(d);
    XkbSetDetectableAutoRepeat(d, True, nullptr);
    x->record = XKeysymToKeycode(d, XK_r);
    x->pause = XKeysymToKeycode(d, XK_p);
    hasRecordKey = grab(d, x->root, x->record);
    hasPauseKey = grab(d, x->root, x->pause);
    auto notifier = new QSocketNotifier(ConnectionNumber(d), QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, [this, d] {
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            if (event.type == KeyRelease) {
                x->down.remove(event.xkey.keycode);
                continue;
            }
            if (event.type != KeyPress || x->down.contains(event.xkey.keycode))
                continue;
            x->down.insert(event.xkey.keycode);
            if (int(event.xkey.keycode) == x->record)
                emit recordKey();
            if (int(event.xkey.keycode) == x->pause)
                emit pauseKey();
        }
    });
}
Desktop::~Desktop()
{
    if (x->display)
        XCloseDisplay(x->display);
}
bool Desktop::available() const
{
    return x->display;
}

bool Desktop::hasWindowManager() const
{
    if (!x->display)
        return false;
    const QByteArray key = "WM_S" + QByteArray::number(DefaultScreen(x->display));
    Atom selection = XInternAtom(x->display, key.constData(), True);
    return selection != None && XGetSelectionOwner(x->display, selection) != None;
}

QVector<WindowInfo> Desktop::windows() const
{
    QVector<WindowInfo> out;
    Display *d = x->display;
    if (!d)
        return out;
    CheckedRequest guard(d);
    Window *list = nullptr;
    unsigned count = 0;
    Window root, parent;
    Atom type;
    int format;
    unsigned long n, remaining;
    unsigned char *data = nullptr;
    auto property = [&](Window w, const char *key) {
        data = nullptr;
        return XGetWindowProperty(d, w, XInternAtom(d, key, False), 0, 4096, False, AnyPropertyType, &type,
                                  &format, &n, &remaining, &data) == Success &&
               data && n > 0;
    };
    if (property(x->root, "_NET_CLIENT_LIST_STACKING") && format == 32) {
        list = reinterpret_cast<Window *>(data);
        count = n;
    } else {
        if (data)
            XFree(data);
        XQueryTree(d, x->root, &root, &parent, &list, &count);
    }
    for (int i = int(count) - 1; i >= 0; --i) {
        Window w = list[i];
        XWindowAttributes a;
        if (QWidget::find(w) || !XGetWindowAttributes(d, w, &a) || a.map_state != IsViewable ||
            a.override_redirect || a.width < 16 || a.height < 16)
            continue;
        QString title;
        for (auto prop : {"_NET_WM_NAME", "WM_NAME"}) {
            if (property(w, prop) && format == 8)
                title = QString::fromUtf8(reinterpret_cast<char *>(data), int(n)).trimmed();
            if (data)
                XFree(data);
            if (!title.isEmpty())
                break;
        }
        if (title.isEmpty())
            continue;
        Window child;
        int px = 0, py = 0;
        XTranslateCoordinates(d, w, x->root, 0, 0, &px, &py, &child);
        out.push_back({quint32(w), title, QRect(px, py, a.width, a.height)});
    }
    if (list)
        XFree(list);
    return out;
}

QRect Desktop::pixels(QScreen *s)
{
    return QRect(s->geometry().topLeft(), s->size() * s->devicePixelRatio());
}
#endif

void Desktop::pickArea(std::function<void(QRect)> callback)
{
    QList<Picker *> overlays;
    for (auto screen : QGuiApplication::screens())
        overlays << new Picker(screen);
    for (auto picker : overlays) {
        picker->finish = [overlays, callback](QRect r) {
            for (auto w : overlays) {
                w->hide();
                w->deleteLater();
            }
            callback(r);
        };
        picker->activate = [overlays, picker] {
            for (auto w : overlays)
                if (w != picker)
                    w->reset();
            picker->activateWindow();
        };
        picker->show();
        if (picker->geometry().contains(QCursor::pos()))
            picker->activateWindow();
    }
}
