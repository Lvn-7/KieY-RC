#include "editor.h"
#include "i18n.h"

namespace
{
void require(bool ok, const char *message)
{
    if (!ok)
        qFatal("%s", message);
}

void mouse(Timeline *timeline, QEvent::Type type, QPoint point)
{
    auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    auto held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, point, timeline->mapToGlobal(point), button, held, Qt::NoModifier);
    QApplication::sendEvent(timeline, &event);
}

void exerciseEditor(QApplication &app, bool english)
{
    i18n::setEnglish(english);
    // An empty path exercises real widgets without running decoders or reading user files.
    Media media{{},
                {1280, 720},
                8,
                20,
                english ? QStringList{"System audio", "Microphone"} : QStringList{"系统声音", "麦克风"}};
    Editor editor(media, false);
    editor.resize(1080, 750);
    editor.show();
    app.processEvents();
    require(editor.windowTitle() == (english ? "Editor · KieY-RC" : "剪辑台 · KieY-RC"),
            "Wrong editor language");
    auto timeline = editor.findChild<Timeline *>();
    auto speed = editor.findChild<QComboBox *>("speed");
    auto gain = editor.findChild<QSpinBox *>();
    require(timeline && speed, "Expected timeline and playback speed controls");
    auto level = timeline->findChild<QPushButton *>("gain");
    require(level && level->accessibleName() == (english ? "System audio volume" : "系统声音音量"),
            "Wrong audio control language");
    require(gain && !gain->isVisible(), "Audio controls should only appear for detached sound");
    const auto &edit = editor.currentEdit();
    auto click = [&](const char *name) {
        auto b = editor.findChild<QPushButton *>(name);
        require(b && b->isVisible() && b->isEnabled(), name);
        b->click();
        app.processEvents();
    };
    auto select = [&](int track, int index) {
        const auto point = timeline->clipRect({track, index}).center();
        require(timeline->rect().contains(point), "Clip outside timeline");
        mouse(timeline, QEvent::MouseButtonPress, point);
        mouse(timeline, QEvent::MouseButtonRelease, point);
    };
    auto rate = [&](double value) {
        auto index = speed->findData(value);
        require(index >= 0 && speed->isEnabled(), "Speed setting unavailable");
        speed->setCurrentIndex(index);
        emit speed->activated(index);
    };

    select(-1, 0);
    click("splitClip");
    require(edit.spans.size() == 2 && edit.spans[0].end == 4 && edit.spans[1].start == 4,
            "Midpoint split did not create adjacent clips");
    select(-1, 1);
    rate(2);
    require(edit.spans[0].speed == 1 && edit.spans[1].speed == 2 && edits::length(edit) == 6,
            "Speed change affected the wrong clip");
    require(timeline->clipRect({-1, 0}).width() > timeline->clipRect({-1, 1}).width(),
            "Timeline did not reflect changed duration");
    select(-1, 0);
    require(speed->currentData().toDouble() == 1, "Selection did not refresh speed");
    click("deleteClip");
    require(edit.spans.size() == 1 && edit.spans.first().start == 4, "Deleted wrong video clip");
    click("undoEdit");
    require(edit.spans.size() == 2 && edit.spans.last().speed == 2, "Undo lost clip settings");
    click("redoEdit");
    require(edit.spans.size() == 1, "Redo did not reapply deletion");
    click("undoEdit");

    select(-1, 1);
    const auto clip = timeline->clipRect({-1, 1});
    const QPoint edge(clip.right() - 2, clip.center().y());
    const QPoint target = edge - QPoint(clip.width() / 2, 0);
    mouse(timeline, QEvent::MouseButtonPress, edge);
    mouse(timeline, QEvent::MouseMove, target);
    mouse(timeline, QEvent::MouseButtonRelease, target);
    require(edit.spans.last().end == 6 && edits::length(edit) == 5, "Incorrect trim on a sped-up clip");
    click("undoEdit");

    click("detachAudio");
    require(editor.findChild<QPushButton *>("detachAudio")->text().trimmed() ==
                (english ? "Audio detached" : "音频已分离"),
            "Wrong detach status language");
    require(edit.detached && edit.audio[0].size() == 2 && edit.audio[1].size() == 2,
            "Detaching audio lost the previous split");
    select(0, 0);
    click("splitClip");
    require(edit.audio[0].size() == 3 && edit.audio[1].size() == 2 && edit.spans.size() == 2,
            "Audio split modified an unrelated track");
    select(0, 1);
    const auto gap = timeline->clipRect({0, 1}).center();
    click("deleteClip");
    mouse(timeline, QEvent::MouseButtonPress, gap);
    mouse(timeline, QEvent::MouseButtonRelease, gap);
    require(!editor.findChild<QPushButton *>("deleteClip")->isEnabled() && !speed->isEnabled(),
            "An empty audio gap must not target a video clip");
    require(edit.audio[0].size() == 2 && edit.audio[0].first().end == 2 && edit.audio[0].last().at == 4,
            "Audio deletion shifted the remaining clips");
    select(0, 0);
    require(gain->isVisible(), "Detached audio has no clip volume setting");
    gain->setValue(45);
    require(edit.audio[0].first().gain == .45 && edit.audio[0].last().gain == 1 &&
                edit.audio[1].first().gain == 1,
            "Clip volume change affected other audio");
    rate(2);
    require(edit.audio[0].first().speed == 2 && edit.audio[1].first().speed == 1 &&
                edit.spans.first().speed == 1,
            "Detached audio speed change affected another track");

    // The second audio clip now spans 4–12 s, beyond the 6 s video.
    select(1, 1);
    rate(.5);
    select(1, 1);
    gain->setValue(60);
    click("splitClip");
    require(edit.audio[1].size() == 3 && edit.audio[1].last().at == 8,
            "Changing gain pulled the playhead back to the video end");

    select(-1, 0);
    click("cropMode");
    require(editor.findChild<QPushButton *>("cropMode")->text().trimmed() ==
                (english ? "Apply crop" : "完成裁剪"),
            "Wrong crop action language");
    for (auto button : editor.findChildren<QPushButton *>("ratio"))
        if (button->text() == "1:1")
            button->click();
    require(!edit.crop.isEmpty() && edit.crop.width() == edit.crop.height(), "Square crop unavailable");
    click("resetCrop");
    require(edit.crop.isEmpty(), "Reset did not restore the original picture");
}
} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir sandbox;
    require(sandbox.isValid(), "Cannot isolate editor settings");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    for (auto key : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME"})
        qputenv(key, sandbox.path().toUtf8());
#ifdef Q_OS_WIN
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, sandbox.path());
#endif
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QFile sheet(":/style.qss");
    require(sheet.open(QIODevice::ReadOnly), "Missing application stylesheet");
    app.setStyleSheet(QString::fromUtf8(sheet.readAll()));

    exerciseEditor(app, false);
    exerciseEditor(app, true);
    return 0;
}
