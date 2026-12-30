#include "ui.h"
#include "i18n.h"

QIcon ui::icon(const QString &name, const QString &color)
{
    static QHash<QString, QIcon> cache;
    const auto id = name + color;
    if (auto it = cache.constFind(id); it != cache.cend())
        return it.value();
    static const QHash<QString, QString> paths = {
        {"globe", "M21.5 12a9.5 9.5 0 1 1-19 0 9.5 9.5 0 1 1 19 0ZM2.5 12h19M12 2.5c-5.3 5.3-5.3 13.7 0 19 "
                  "5.3-5.3 5.3-13.7 0-19Z"},
        {"open", "M3 18V5h7l3 3h7v3 M3 19l3-8h16l-3 8Z"},
        {"editFile", "M13 4H6a3 3 0 0 0-3 3v11a3 3 0 0 0 3 3h11a3 3 0 0 0 3-3v-6 M10 14l.6-3L19 2.6a1.4 1.4 "
                     "0 0 1 2 0l.4.4a1.4 1.4 0 0 1 0 2L13 13.4z"},
        {"refresh", "M20 4v5h-5 M4 20v-5h5 M20 9a8.4 8.4 0 0 0-15.5-1 M4 15a8.4 8.4 0 0 0 15.5 1"},
        {"close", "M6 6l12 12M6 18L18 6"},
        {"minus", "M5 12h14"},
        {"speaker", "M3 9h4l5-4v14l-5-4H3z M16 9q3 3 0 6 M19 6q6 6 0 12"},
        {"mic", "M9 6a3 3 0 0 1 6 0v6a3 3 0 0 1-6 0z M5 11a7 7 0 0 0 14 0 M12 18v3m-3 0h6"},
        {"display", "M3 4h18v13H3z M12 17v3m-4 0h8"},
        {"window", "M3 4h18v16H3z M3 9h18 M6 6.5h.3m2.5 0h.3"},
        {"area", "M3 8V3h5 M16 3h5v5 M21 16v5h-5 M8 21H3v-5 M9 12h6m-3-3v6"},
        {"history", "M3 11a9 9 0 1 1 1 5 M3 5v6h6 M12 7v5l3 2"},
        {"back", "M19 12H5m6-6-6 6 6 6"},
        {"trash", "M4 6h16M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7M14 10v7"},
        {"split", "M9 5H4v14h5M15 5h5v14h-5M12 2v20"},
        {"detach", "M3 4h18v7H3zM4 17v2M8 15v6M12 14v8M16 16v4M20 17v2"},
        {"mute", "M3 9h4l5-4v14l-5-4H3zM16 9l6 6m0-6l-6 6"},
        {"plus", "M4 12h16M12 4v16"},
        {"fit", "M3 9V4h5M16 4h5v5M21 15v5h-5M8 20H3v-5M6 12h12"},
        {"undo", "M3 10h11q7 0 7 8 M8 5l-5 5 5 5"},
        {"redo", "M21 10H10q-7 0-7 8 M16 5l5 5-5 5"},
        {"crop", "M7 3v14h14 M3 7h14v14"},
        {"pause", "M8 5v14M16 5v14"},
        {"play", "M6 4l13 8-13 8Z"},
        {"stop", "M5 5h14v14H5z"},
        {"record", "M12 5a7 7 0 1 1-.01 0Z"},
        {"export", "M12 16V3m-5 5 5-5 5 5 M4 14v6h16v-6"},
        {"check", "M4 12l5 5L20 6"},
        {"trim", "M7 4H4v16h3m10 0h3V4h-3M8 12h8"},
        {"next", "M6 5l10 7-10 7z M19 5v14"},
        {"prev", "M18 5 8 12l10 7z M5 5v14"},
        {"film", "M3 5h18v14H3zM10 9l5 3-5 3z"}};
    const bool solid = name == "play" || name == "record" || name == "stop";
    const QString svg =
        QStringLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64' viewBox='0 0 24 24'><path d='%1' "
            "fill='%2' stroke='%3' stroke-width='%4' stroke-linecap='round' stroke-linejoin='round'/></svg>")
            .arg(paths.value(name), solid ? color : "none", color, name == "pause" ? "3.6" : "1.8");
    QPixmap p;
    p.loadFromData(svg.toUtf8(), "SVG");
    return cache.insert(id, QIcon(p)).value();
}

QLabel *ui::label(const QString &text, const char *style)
{
    auto l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(style);
    return l;
}

QPushButton *ui::button(const QString &text, const char *style, const QString &symbol)
{
    auto b = new QPushButton(text);
    b->setAutoDefault(false);
    b->setObjectName(style);
    if (!symbol.isEmpty()) {
        b->setIcon(icon(symbol, b->objectName() == "primary" ? "#ffffff" : "#373e48"));
        b->setIconSize({18, 18});
    }
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QPushButton *ui::tool(const QString &symbol, const QString &tip)
{
    auto b = button({}, "ghost", symbol);
    b->setFixedSize(34, 34);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    return b;
}

QFrame *ui::panel()
{
    auto p = new QFrame;
    p->setObjectName("panel");
    return p;
}
QFrame *ui::divider()
{
    auto f = new QFrame;
    f->setObjectName("divider");
    return f;
}
QFrame *ui::separator(int height)
{
    auto line = new QFrame;
    line->setObjectName("separator");
    line->setFixedWidth(1);
    if (height > 0)
        line->setFixedHeight(height);
    return line;
}
QHBoxLayout *ui::row(int spacing)
{
    auto l = new QHBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(spacing);
    return l;
}
QVBoxLayout *ui::column(int spacing)
{
    auto l = new QVBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(spacing);
    return l;
}

QString ui::timecode(double seconds, bool fractions)
{
    const int ms = qMax(0, qRound(seconds * 1000));
    QString t =
        QStringLiteral("%1:%2").arg(ms / 60000, 2, 10, QChar('0')).arg(ms / 1000 % 60, 2, 10, QChar('0'));
    if (fractions)
        t += QStringLiteral(".%1").arg(ms % 1000 / 10, 2, 10, QChar('0'));
    return t;
}
QString ui::pixels(QSize size)
{
    return QString("%1 × %2").arg(size.width()).arg(size.height());
}
QString ui::clockName()
{
    return QDateTime::currentDateTime().toString("'KieY-'yyyyMMdd-HHmmss");
}
void ui::warn(QWidget *parent, const QString &message)
{
    QMessageBox box(QMessageBox::Warning, "KieY-RC", message, QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.button(QMessageBox::Ok)->setText(i18n::text("知道了", "OK"));
    box.exec();
}
QSpinBox *ui::number(int min, int max, int value, QString suffix)
{
    auto n = new QSpinBox;
    n->setRange(min, max);
    n->setValue(value);
    n->setSuffix(suffix);
    n->setKeyboardTracking(false);
    n->setAlignment(Qt::AlignCenter);
    return n;
}
