#include "i18n.h"
#include "output.h"
#include <QtWidgets>

namespace
{
void require(bool ok, const char *message)
{
    if (!ok)
        qFatal("%s", message);
}

QPushButton *button(OutputDialog &dialog, const QString &id)
{
    for (auto b : dialog.findChildren<QPushButton *>())
        if (b->isVisible() && b->isEnabled() &&
            (b->objectName() == id || b->accessibleName() == id || b->text().trimmed() == id))
            return b;
    qFatal("Missing export control: %s", qPrintable(id));
}
} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir sandbox;
    require(sandbox.isValid(), "Cannot isolate export settings");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    for (auto key : {"HOME", "XDG_CONFIG_HOME", "XDG_CONFIG_DIRS", "XDG_DATA_HOME"})
        qputenv(key, sandbox.path().toUtf8());
#ifdef Q_OS_WIN
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
#endif
    QApplication app(argc, argv);
    app.setOrganizationName("KieY-RC");
    app.setApplicationName("output-test");
    app.setStyle("Fusion");
    QFile sheet(":/style.qss");
    require(sheet.open(QIODevice::ReadOnly), "Missing application stylesheet");
    app.setStyleSheet(QString::fromUtf8(sheet.readAll()));
    QSettings settings;
    settings.setValue("folder", sandbox.path());

    const auto input = sandbox.filePath("demo.mkv");
    const QStringList args{
        "-nostdin", "-v",   "error", "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=10:duration=1",
        "-c:v",     "ffv1", input};
    require(QProcess::execute("ffmpeg", args) == 0, "Cannot create silent video");
    const auto media = probeMedia(input);
    require(!media.path.isEmpty() && media.audio.isEmpty(), "Expected silent input");
    Edit edit;
    edit.spans = {{0, media.duration}};
    const QString mp4Key = "export/mp4/targetMB", gifKey = "export/gif/targetMB";
    for (bool gif : {false, true}) {
        OutputDialog dialog(media, edit, nullptr);
        dialog.show();
        auto checkTarget = [&](int mb) {
            for (int value : {0, 3, 5, 10})
                require(button(dialog, "target" + QString::number(value))->isChecked() == (value == mb),
                        "Wrong size preset or multiple presets active");
        };
        // Only the exported format's settings survive closing the dialog.
        checkTarget(gif ? 3 : 0);
        button(dialog, "target3")->click();
        button(dialog, "GIF 动图")->click();
        checkTarget(0);
        button(dialog, "target10")->click();
        checkTarget(10);
        button(dialog, "target0")->click();
        checkTarget(0);
        button(dialog, "target5")->click();
        button(dialog, "MP4 视频")->click();
        checkTarget(3);
        if (gif) {
            button(dialog, "GIF 动图")->click();
            checkTarget(5);
        }
        require(!settings.contains(gifKey) && (gif || !settings.contains(mp4Key)),
                "Changing settings saved a preset before export");
        QString exported;
        QObject::connect(&dialog, &OutputDialog::exported, [&](const QString &path) { exported = path; });
        QTimer::singleShot(0, button(dialog, gif ? "导出 GIF" : "导出 MP4"), &QPushButton::click);
        require(dialog.exec() == QDialog::Accepted, "Export dialog did not finish");
        require(exported == sandbox.filePath(gif ? "demo.gif" : "demo.mp4") && QFileInfo(exported).size() > 0,
                "Missing export or incorrect filename");
        auto result = probeMedia(exported);
        require(result.size == media.size && result.audio.isEmpty(), "Invalid silent export");
        require(settings.value(mp4Key).toInt() == 3 && settings.value(gifKey).toInt() == (gif ? 5 : 0),
                "Did not remember the selected format's preset");
    }
    // Reopen with English labels and the presets saved in the Chinese UI.
    i18n::setEnglish(true);
    auto preview = media;
    preview.path = sandbox.filePath("demo.mp4");
    preview.size = {3840, 2160};
    OutputDialog english(preview, edit, nullptr);
    english.show();
    require(button(english, "Animated GIF")->isChecked() && button(english, "target5")->isChecked(),
            "Language change lost GIF settings");
    button(english, "MP4 video")->click();
    app.processEvents();
    require(button(english, "target3")->isChecked() && button(english, "target0")->text() == "Off",
            "Missing English target size controls");
    button(english, "Export MP4");
    for (auto combo : english.findChildren<QComboBox *>())
        if (combo->isVisible())
            require(combo->width() >= combo->minimumSizeHint().width(), "English preset clipped");
    bool hasName = false;
    for (auto field : english.findChildren<QLineEdit *>())
        hasName |= field->accessibleName() == "File name" && field->text() == "demo-edited";
    require(hasName, "Missing English filename suffix");
    return 0;
}
