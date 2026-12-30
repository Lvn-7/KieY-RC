#pragma once
#include <QtWidgets>

namespace ui
{
QIcon icon(const QString &name, const QString &color = "#373e48");
QLabel *label(const QString &text, const char *style = "");
QPushButton *button(const QString &text, const char *style = "", const QString &symbol = {});
QPushButton *tool(const QString &symbol, const QString &tip);
QFrame *panel();
QFrame *divider();
QFrame *separator(int height = 0);
QHBoxLayout *row(int spacing = 10);
QVBoxLayout *column(int spacing = 10);
QString timecode(double seconds, bool fractions = false);
QString pixels(QSize size);
QString clockName();
void warn(QWidget *parent, const QString &message);
QSpinBox *number(int min, int max, int value, QString suffix = {});
} // namespace ui
