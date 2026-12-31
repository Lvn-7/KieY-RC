#include "studio.h"
#include "ui.h"

int main(int argc, char **argv)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#ifdef Q_OS_WIN
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
#endif
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("KieY-RC");
    QCoreApplication::setApplicationName("KieY-RC");
    QApplication::setApplicationDisplayName("KieY-RC");
#ifndef Q_OS_WIN
    // Qt uses case-sensitive settings paths. Carry over preferences on the first run after the rename.
    QSettings settings;
    if (!QFileInfo::exists(settings.fileName())) {
        const QSettings previous("KieY-rc", "KieY-rc");
        for (const auto &key : previous.allKeys())
            settings.setValue(key, previous.value(key));
    }
#endif
    QApplication::setWindowIcon(QIcon(":/mark.svg"));
    app.setStyle("Fusion");
    QFile sheet(":/style.qss");
    if (sheet.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(sheet.readAll()));
    QPalette palette = app.style()->standardPalette();
    palette.setColor(QPalette::Window, QColor("#f5f6f8"));
    palette.setColor(QPalette::WindowText, QColor("#272b31"));
    palette.setColor(QPalette::Text, QColor("#272b31"));
    palette.setColor(QPalette::ButtonText, QColor("#272b31"));
    palette.setColor(QPalette::Base, QColor("#ffffff"));
    palette.setColor(QPalette::Button, QColor("#f5f6f8"));
    palette.setColor(QPalette::Highlight, QColor("#087af5"));
    app.setPalette(palette);
    app.setQuitOnLastWindowClosed(false);
    Studio studio;
    studio.show();
    if (app.arguments().size() > 1)
        QTimer::singleShot(0, &studio, [&] { studio.open(app.arguments().at(1)); });
    return app.exec();
}
