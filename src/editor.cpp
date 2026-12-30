#include "editor.h"
#include "i18n.h"
#include "output.h"
#include "ui.h"

using namespace ui;
using edits::Clip;

namespace
{
const QVector<QSize> aspects = {{}, {16, 9}, {9, 16}, {4, 3}, {1, 1}, {3, 4}};
const QVector<double> speeds = {.5, .75, 1., 1.25, 1.5, 1.75, 2.};

class AspectButton final : public QPushButton
{
  public:
    explicit AspectButton(QSize aspect) : ratio(aspect)
    {
        setText(ratio.isEmpty() ? i18n::text("自由", "Free")
                                : QString("%1:%2").arg(ratio.width()).arg(ratio.height()));
        setObjectName("ratio");
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setMinimumHeight(26);
        setMaximumHeight(58);
    }
    QSize sizeHint() const override { return {56, 54}; }

  private:
    QSize ratio;
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter p(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        p.drawControl(QStyle::CE_PushButton, option);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink(isChecked() ? "#0667d7" : "#48515c");
        const bool compact = height() < 43;
        const auto center = compact ? QPointF(14, height() / 2.) : QPointF(width() / 2., height() / 2. - 8);
        const int side = compact ? 16 : 20;
        if (ratio.isEmpty())
            ui::icon("area", ink.name()).paint(&p, center.x() - side / 2, center.y() - side / 2, side, side);
        else {
            auto size = QSizeF(ratio).scaled(compact ? 15 : 23, compact ? 13 : 17, Qt::KeepAspectRatio);
            QRectF box(QPointF(), size);
            box.moveCenter(center);
            p.setPen(QPen(ink, 1.55));
            p.setBrush(isChecked() ? QColor("#d3e7ff") : QColor("#fcfdfe"));
            p.drawRoundedRect(box, 2, 2);
        }
        p.setPen(ink);
        const QRect title = compact ? rect().adjusted(21, 0, -3, 0) : QRect(0, height() / 2, width(), 20);
        p.drawText(title, Qt::AlignCenter, text());
    }
};

class FileName final : public QLabel
{
  public:
    explicit FileName(const QString &path) : title(QFileInfo(path).fileName())
    {
        setObjectName("filename");
        setTextFormat(Qt::PlainText);
        setToolTip(path);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

  private:
    const QString title;
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        setText(fontMetrics().elidedText(title, Qt::ElideMiddle, qMin(width() - 2, 280)));
    }
};
} // namespace

Editor::Editor(Media source, bool recorded) : media(std::move(source)), recording(recorded)
{
    setWindowTitle(i18n::text("剪辑台 · KieY-RC", "Editor · KieY-RC"));
    auto bounds = QGuiApplication::primaryScreen()->availableGeometry();
    resize(QSize(1160, 800).boundedTo(bounds.size() - QSize(32, 60)));
    auto base = new QWidget;
    base->setObjectName("base");
    setCentralWidget(base);
    auto layout = column(12);
    layout->setContentsMargins(18, 12, 18, 16);
    base->setLayout(layout);

    auto head = row(6);
    auto back = tool("back", i18n::text("返回录制台", "Back to recorder"));
    auto logo = label({});
    logo->setPixmap(QIcon(":/mark.svg").pixmap(26, 26));
    head->addWidget(back);
    head->addSpacing(3);
    head->addWidget(logo);
    head->addSpacing(2);
    head->addWidget(new FileName(media.path), 1);
    connect(back, &QPushButton::clicked, this, &QWidget::close);
    notice = label({}, "accent");
    notice->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    notice->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    reveal = button(i18n::text(" 打开目录", " Open folder"), "ghost", "open");
    reveal->hide();
    head->addWidget(notice);
    head->addWidget(reveal);
    connect(reveal, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(lastOutput).absolutePath())); });
    undo = tool("undo", i18n::text("撤销  Ctrl+Z", "Undo  Ctrl+Z"));
    redo = tool("redo", i18n::text("重做  Ctrl+Shift+Z", "Redo  Ctrl+Shift+Z"));
    undo->setObjectName("undoEdit");
    redo->setObjectName("redoEdit");
    auto output = button(i18n::text("  导出", "  Export"), "primary", "export");
    head->addWidget(undo);
    head->addWidget(redo);
    head->addSpacing(6);
    head->addWidget(output);
    layout->addLayout(head);
    connect(output, &QPushButton::clicked, this, &Editor::showOutput);
    connect(undo, &QPushButton::clicked, this, [this] { restore(history, future); });
    connect(redo, &QPushButton::clicked, this, [this] { restore(future, history); });

    auto mid = row(12);
    auto stage = panel();
    auto preview = column(6);
    stage->setLayout(preview);
    preview->setContentsMargins(10, 10, 10, 7);
    canvas = new Canvas(media.size);
    preview->addWidget(canvas, 1);
    auto transport = row(6);
    transport->setContentsMargins(6, 0, 6, 0);
    position = label({}, "time");
    auto prev = tool("prev", i18n::text("上一帧  ←", "Previous frame  ←"));
    auto play = tool("play", i18n::text("播放 / 暂停  空格", "Play / pause  Space"));
    auto next = tool("next", i18n::text("下一帧  →", "Next frame  →"));
    play->setIconSize({22, 22});
    auto resolution =
        label(pixels(media.size) + "  ·  " + QString::number(media.fps, 'f', 0) + " fps", "muted");
    resolution->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    transport->addWidget(position, 1);
    for (auto b : {prev, play, next})
        transport->addWidget(b);
    transport->addWidget(resolution, 1);
    preview->addLayout(transport);
    mid->addWidget(stage, 1);
    mid->addWidget(sidebar());
    layout->addLayout(mid, 1);
    layout->addWidget(tracks());

    connect(canvas, &Canvas::cropped, this, [this](QRect r) {
        auto change = edit;
        change.crop = r;
        apply(change, selected, cursor);
    });
    connect(canvas, &Canvas::toggle, this, &Editor::toggle);
    connect(&player, &Player::positionChanged, this,
            [this](double t) { displayTime(edits::toProject(edit, t)); });
    connect(&player, &Player::frame, canvas, &Canvas::showFrame);
    connect(&player, &Player::playingChanged, this,
            [play](bool playing) { play->setIcon(icon(playing ? "pause" : "play")); });
    connect(&player, &Player::failed, this, [this](const QString &message) { warn(this, message); });
    connect(play, &QPushButton::clicked, this, &Editor::toggle);
    connect(prev, &QPushButton::clicked, this, [this] { step(-1); });
    connect(next, &QPushButton::clicked, this, [this] { step(1); });
    auto shortcut = [this](QPushButton *b, QKeySequence key) {
        connect(new QShortcut(key, this), &QShortcut::activated, b, &QPushButton::click);
    };
    shortcut(play, Qt::Key_Space);
    shortcut(prev, Qt::Key_Left);
    shortcut(next, Qt::Key_Right);
    shortcut(split, QKeySequence("Ctrl+B"));
    shortcut(split, Qt::Key_S);
    shortcut(undo, QKeySequence::Undo);
    shortcut(redo, QKeySequence("Ctrl+Shift+Z"));
    shortcut(remove, Qt::Key_Delete);
    shortcut(output, QKeySequence("Ctrl+E"));
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this, [this] {
        cropMode->setChecked(false);
        timeline->cancelDrag();
    });
    edit.spans = {{0, media.duration}};
    player.load(media);
    refresh();
}

QWidget *Editor::sidebar()
{
    auto side = panel();
    side->setFixedWidth(232);
    // Leave the preview and the timeline visible on short or scaled displays.
    auto scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto surface = new QWidget;
    surface->setMinimumHeight(312);
    auto box = column(7);
    surface->setLayout(box);
    scroll->setWidget(surface);
    auto outer = column(0);
    outer->addWidget(scroll);
    side->setLayout(outer);
    box->setContentsMargins(16, 12, 16, 14);
    auto heading = row();
    heading->addWidget(label(i18n::text("画面", "Video"), "filename"));
    heading->addStretch();
    resetCrop = button(i18n::text(" 还原", " Reset"), "resetCrop", "history");
    resetCrop->setToolTip(i18n::text("还原整段视频的原始画面", "Reset the crop for the entire video"));
    heading->addWidget(resetCrop);
    box->addLayout(heading);

    cropMode = button(i18n::text("  裁剪画面", "  Crop"), "cropMode", "crop");
    cropMode->setCheckable(true);
    cropMode->setToolTip(
        i18n::text("在预览上拖动裁剪框，点击完成裁剪查看成片效果",
                   "Drag the crop box in the preview, then click Apply crop to see the result"));
    box->addWidget(cropMode);
    connect(cropMode, &QPushButton::toggled, this, [this](bool active) {
        if (active)
            player.pause();
        canvas->setCropping(active);
        cropMode->setText(active ? i18n::text("  完成裁剪", "  Apply crop")
                                 : i18n::text("  裁剪画面", "  Crop"));
        cropMode->setIcon(icon(active ? "check" : "crop", active ? "#0667d7" : "#373e48"));
    });
    connect(resetCrop, &QPushButton::clicked, this, [this] {
        auto change = edit;
        change.crop = {};
        apply(change, selected, cursor, 0);
        cropMode->setChecked(false);
    });
    auto dimensions = row();
    dimensions->addWidget(label(i18n::text("画面比例", "Aspect ratio"), "muted"));
    dimensions->addStretch();
    cropSize = label({}, "muted");
    dimensions->addWidget(cropSize);
    box->addLayout(dimensions);
    auto grid = new QGridLayout;
    grid->setSpacing(6);
    ratios = new QButtonGroup(this);
    for (int i = 0; i < aspects.size(); ++i) {
        auto b = new AspectButton(aspects[i]);
        ratios->addButton(b, i);
        grid->addWidget(b, i / 3, i % 3);
        connect(b, &QPushButton::clicked, this, [this, i] {
            if (aspect != i) {
                auto change = edit;
                if (i)
                    change.crop = Canvas::fitAspect(media.size, aspects[i]);
                apply(change, selected, cursor, i);
            }
            cropMode->setChecked(true);
        });
    }
    box->addLayout(grid);
    box->addStretch(1);
    box->addWidget(divider());
    auto settings = row();
    speed = new QComboBox;
    speed->setObjectName("speed");
    speed->setAccessibleName(i18n::text("所选片段的播放速度", "Playback speed of the selected clip"));
    for (double value : speeds)
        speed->addItem(QString::number(value) + " ×", value);
    speed->setFixedWidth(108);
    settings->addWidget(label(i18n::text("播放速度", "Speed"), "strong"));
    settings->addStretch();
    settings->addWidget(speed);
    box->addLayout(settings);
    rate = new QSlider(Qt::Horizontal);
    rate->setRange(0, speeds.size() - 1);
    rate->setAccessibleName(i18n::text("片段变速", "Clip speed"));
    rate->setTracking(false);
    rate->setFixedHeight(18);
    auto controls = column(2);
    controls->addWidget(rate);
    auto ticks = row();
    for (auto text : {"0.5×", "1×", "1.5×", "2×"}) {
        if (ticks->count())
            ticks->addStretch();
        ticks->addWidget(label(text, "small"));
    }
    controls->addLayout(ticks);
    box->addLayout(controls);
    connect(speed, qOverload<int>(&QComboBox::activated), this,
            [this](int index) { changeSpeed(speed->itemData(index).toDouble()); });
    connect(rate, &QSlider::sliderMoved, speed, &QComboBox::setCurrentIndex);
    connect(rate, &QSlider::valueChanged, this, [this](int v) { changeSpeed(speeds[v]); });
    box->addStretch(2);
    box->addWidget(divider());
    auto summary = row();
    clipName = label({}, "muted");
    clipTime = label({}, "accent");
    summary->addWidget(clipName);
    summary->addStretch();
    summary->addWidget(clipTime);
    box->addLayout(summary);
    return side;
}

QWidget *Editor::tracks()
{
    auto panelBody = panel();
    auto footer = column(6);
    footer->setContentsMargins(14, 8, 14, 4);
    panelBody->setLayout(footer);
    auto tools = row(6);
    tools->addStrut(38);
    split = button(i18n::text(" 分割", " Split"), "splitClip", "split");
    split->setToolTip(
        i18n::text("在播放头处分割所选片段  Ctrl+B", "Split the selected clip at the playhead  Ctrl+B"));
    remove = button(i18n::text(" 删除", " Delete"), "deleteClip", "trash");
    remove->setToolTip(i18n::text("删除所选片段  Delete", "Delete the selected clip  Delete"));
    trim = button(i18n::text(" 裁剪区域", " Trim"), "trimClip", "trim");
    trim->setToolTip(i18n::text("裁掉播放头左侧或右侧，也可拖动片段两端",
                                "Trim to either side of the playhead or drag a clip edge"));
    detach = button(i18n::text(" 音频分离", " Detach audio"), "detachAudio", "detach");
    for (auto b : {split, remove, trim})
        tools->addWidget(b);
    tools->addWidget(separator(18));
    tools->addWidget(detach);
    gainControl = new QWidget;
    auto audio = row(5);
    gainControl->setLayout(audio);
    audio->addWidget(label(i18n::text("片段音量", "Clip volume"), "muted"));
    gain = number(0, 200, 100, "%");
    gain->setFixedWidth(98);
    gain->setAccessibleName(i18n::text("所选音频片段音量", "Volume of the selected audio clip"));
    audio->addWidget(gain);
    tools->addWidget(gainControl);
    tools->addStretch();
    auto fit = tool("fit", i18n::text("显示完整时间轴", "Fit timeline to window"));
    auto smaller = tool("minus", i18n::text("缩小时间轴", "Zoom out"));
    auto bigger = tool("plus", i18n::text("放大时间轴", "Zoom in"));
    auto zoom = new QSlider(Qt::Horizontal);
    zoom->setAccessibleName(i18n::text("时间轴缩放", "Timeline zoom"));
    zoom->setRange(0, 60);
    zoom->setFixedWidth(94);
    zoom->setFixedHeight(20);
    tools->addWidget(fit);
    tools->addWidget(smaller);
    tools->addWidget(zoom);
    tools->addWidget(bigger);
    footer->addLayout(tools);
    footer->addWidget(divider());
    timeline = new Timeline(media);
    footer->addWidget(timeline);
    connect(fit, &QPushButton::clicked, this, [zoom] { zoom->setValue(0); });
    connect(smaller, &QPushButton::clicked, this, [zoom] { zoom->setValue(zoom->value() - 5); });
    connect(bigger, &QPushButton::clicked, this, [zoom] { zoom->setValue(zoom->value() + 5); });
    connect(zoom, &QSlider::valueChanged, timeline, &Timeline::setZoom);
    connect(timeline, &Timeline::zoomChanged, zoom, &QSlider::setValue);
    connect(split, &QPushButton::clicked, this, &Editor::splitClip);
    connect(remove, &QPushButton::clicked, this, &Editor::deleteClip);
    connect(trim, &QPushButton::clicked, this,
            [this] { clipMenu(trim->mapToGlobal(QPoint(0, trim->height() + 3)), true); });
    connect(detach, &QPushButton::clicked, this, [this] {
        auto next = edit;
        edits::detach(next, media.audio.size());
        apply(next, selected, cursor);
    });
    connect(timeline, &Timeline::scrub, this, &Editor::seek);
    connect(timeline, &Timeline::adjusted, this, &Editor::adjustClip);
    connect(timeline, &Timeline::menuRequested, this, [this](QPoint pos) { clipMenu(pos, false); });
    connect(timeline, &Timeline::volumeChanged, this, [this](int t, double value) {
        auto change = edit;
        change.volume[t] = value;
        apply(change, selected, cursor);
    });
    connect(gain, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        if (!selected.video() && selected.valid(edit)) {
            auto change = edit;
            selected.lane(change)[selected.index].gain = value / 100.;
            apply(change, selected, cursor);
        }
    });
    return panelBody;
}

void Editor::toggle()
{
    if (player.playing())
        player.pause();
    else {
        cropMode->setChecked(false);
        player.play();
    }
}

Editor::Snapshot Editor::snapshot() const
{
    return {edit, selected, cursor, aspect, revision};
}

void Editor::restore(QVector<Snapshot> &from, QVector<Snapshot> &to)
{
    if (from.isEmpty())
        return;
    player.pause();
    to.append(snapshot());
    auto prev = from.takeLast();
    edit = std::move(prev.edit);
    selected = prev.selected;
    cursor = prev.time;
    aspect = prev.aspect;
    revision = prev.revision;
    refresh();
}

void Editor::apply(Edit next, Clip clip, double time, int ratio)
{
    player.pause();
    history.append(snapshot());
    if (history.size() > 100)
        history.removeFirst();
    future.clear();
    edit = std::move(next);
    selected = clip;
    cursor = time;
    if (ratio >= 0)
        aspect = ratio;
    revision = ++nextRevision;
    refresh();
}

void Editor::refresh()
{
    undo->setEnabled(!history.isEmpty());
    redo->setEnabled(!future.isEmpty());
    cropSize->setText(pixels(edit.crop.isEmpty() ? media.size : edit.crop.size()));
    resetCrop->setEnabled(!edit.crop.isEmpty() || aspect != 0);
    ratios->button(aspect)->setChecked(true);
    canvas->setAspect(aspects[aspect]);
    canvas->setCrop(edit.crop);
    detach->setEnabled(!media.audio.isEmpty() && !edit.detached);
    detach->setText(media.audio.isEmpty() ? i18n::text(" 无音频", " No audio")
                    : edit.detached       ? i18n::text(" 音频已分离", " Audio detached")
                                          : i18n::text(" 音频分离", " Detach audio"));
    detach->setToolTip(edit.detached ? i18n::text("可单独选择、分割和移动音频片段",
                                                  "Select, split, and move audio clips independently")
                                     : i18n::text("让音轨保留当前时序，独立于后续视频剪辑",
                                                  "Keep audio in place when editing video clips"));
    timeline->setEdit(edit);
    player.setEdit(edit);
    showSelection();
    const double time = selected.video() ? qBound(0., cursor, edits::length(edit)) : qMax(0., cursor);
    const auto source = edits::toSource(edit, time);
    if (qAbs(player.position() - source) > 1e-7)
        player.seek(source);
    displayTime(time);
    notice->clear();
    reveal->hide();
}

void Editor::showSelection()
{
    timeline->select(selected);
    const bool active = selected.valid(edit);
    speed->setEnabled(active);
    rate->setEnabled(active);
    remove->setEnabled(active && (!selected.video() || edit.spans.size() > 1));
    gainControl->setVisible(active && !selected.video());
    const QSignalBlocker block(rate), guard(gain);
    if (!active) {
        speed->setCurrentIndex(-1);
        clipName->setText(i18n::text("未选择片段", "No clip selected"));
        clipTime->clear();
        return;
    }
    const auto s = selected.timed(edit);
    auto index = speed->findData(s.speed);
    speed->setCurrentIndex(index);
    rate->setValue(index);
    clipName->setText(i18n::text("片段 %1", "Clip %1").arg(selected.index + 1, 2, 10, QChar('0')));
    clipTime->setText(timecode(s.duration(), true));
    if (!selected.video())
        gain->setValue(qRound(s.gain * 100));
}

void Editor::displayTime(double time)
{
    cursor = time;
    auto s = selected.valid(edit) ? selected.timed(edit) : Span{};
    if (player.playing() && (time < s.at || time >= s.at + s.duration())) {
        const int i = edits::indexAt(selected.video() ? edits::videoTrack(edit) : selected.lane(edit), time);
        if (i != selected.index && time < edits::length(edit) - 1e-8) {
            selected.index = i;
            showSelection();
            s = selected.valid(edit) ? selected.timed(edit) : Span{};
        }
    }
    split->setEnabled(edits::canSplit(s, edits::sourceAt(s, time, media.fps), media.fps));
    trim->setEnabled(split->isEnabled() || (selected.valid(edit) && selected.lane(edit).size() > 1));
    position->setText(timecode(time, true) + " / " + timecode(edits::length(edit), true));
    timeline->setPosition(time);
}

void Editor::seek(double time, Clip id)
{
    player.pause();
    if (id.index != selected.index || id.track != selected.track) {
        selected = id;
        showSelection();
    }
    player.seek(edits::toSource(edit, time));
    if (!selected.video() && time > edits::length(edit))
        displayTime(time);
}

void Editor::step(int direction)
{
    const auto track = edits::videoTrack(edit);
    int i = edits::indexAt(track, cursor);
    if (i < 0)
        i = track.size() - 1;
    double t = qMin(cursor, edits::length(edit)) + direction / (media.fps * track[i].speed);
    if (direction < 0 && t < track[i].at && i > 0)
        t = track[i].at - 1. / (media.fps * track[i - 1].speed);
    t = qBound(0., t, edits::length(edit));
    if (!selected.video())
        return seek(t, {selected.track, edits::indexAt(selected.lane(edit), t)});
    const int next = edits::indexAt(track, t);
    seek(t, {-1, next < 0 ? int(track.size()) - 1 : next});
}

void Editor::splitClip()
{
    auto change = edit;
    if (!edits::split(change, selected, cursor, media.fps))
        return;
    Clip right{selected.track, selected.index + 1};
    apply(change, right, right.timed(change).at);
}

void Editor::deleteClip()
{
    auto next = edit;
    auto &lane = selected.lane(next);
    if (selected.video() && lane.size() <= 1)
        return;
    const auto time = selected.timed(edit).at;
    lane.removeAt(selected.index);
    Clip id = selected;
    id.index = selected.video() ? qMin(id.index, int(lane.size()) - 1) : -1;
    apply(next, id, time);
}

void Editor::changeSpeed(double value)
{
    if (!selected.valid(edit))
        return;
    const auto s = selected.timed(edit);
    if (s.speed == value)
        return;
    auto next = edit;
    edits::retime(next, selected, value);
    const double delta = qBound(0., cursor - s.at, s.duration());
    apply(next, selected, s.at + delta * s.speed / value);
}

void Editor::adjustClip(Clip id, Span s)
{
    auto next = edit;
    const auto old = id.timed(edit);
    if (id.video())
        s.at = 0;
    id.lane(next)[id.index] = s;
    const auto start = id.timed(next).at;
    const auto time = s.end != old.end ? start + qMax(0., s.duration() - 1. / (media.fps * s.speed)) : start;
    apply(next, id, time);
}

void Editor::clipMenu(const QPoint &where, bool trimOnly)
{
    if (!selected.valid(edit))
        return;
    player.pause();
    QMenu menu(this);
    menu.setMinimumWidth(172);
    auto add = [&](QPushButton *b) {
        auto a = menu.addAction(b->icon(), b->text().trimmed(), b, &QPushButton::click);
        a->setEnabled(b->isEnabled());
    };
    if (!trimOnly) {
        add(split);
        add(remove);
        auto rates = menu.addMenu(i18n::text("播放速度", "Speed"));
        for (double value : speeds) {
            auto a =
                rates->addAction(QString::number(value) + " ×", this, [this, value] { changeSpeed(value); });
            a->setCheckable(true);
            a->setChecked(selected.timed(edit).speed == value);
        }
        menu.addSeparator();
    }
    auto left = menu.addAction(i18n::text("裁掉片段左侧", "Trim left of playhead"), this, [this] {
        adjustClip(selected, edits::trimmed(edit, selected, true, cursor, media));
    });
    auto right = menu.addAction(i18n::text("裁掉片段右侧", "Trim right of playhead"), this, [this] {
        adjustClip(selected, edits::trimmed(edit, selected, false, cursor, media));
    });
    left->setEnabled(split->isEnabled());
    right->setEnabled(split->isEnabled());
    auto keep = menu.addAction(i18n::text("只保留此片段", "Keep only this clip"), this, [this] {
        auto next = edit;
        const auto s = selected.timed(edit);
        selected.lane(next) = {selected.lane(edit).at(selected.index)};
        apply(next, {selected.track, 0}, selected.video() ? cursor - s.at : cursor);
    });
    keep->setEnabled(selected.lane(edit).size() > 1);
    if (!trimOnly && detach->isEnabled()) {
        menu.addSeparator();
        add(detach);
    }
    menu.exec(where);
}
void Editor::showOutput()
{
    player.pause();
    cropMode->setChecked(false);
    OutputDialog dialog(media, edit, this);
    connect(&dialog, &OutputDialog::exported, this, [this](const QString &path) {
        savedRevision = revision;
        lastOutput = path;
        const QFileInfo file(path);
        const auto size = QLocale().formattedDataSize(file.size(), 1, QLocale::DataSizeSIFormat);
        notice->setText(i18n::text("已导出 ", "Exported ") + file.suffix().toUpper() + "  ·  " + size);
        notice->setToolTip(path);
        reveal->show();
    });
    dialog.exec();
}

void Editor::closeEvent(QCloseEvent *e)
{
    player.pause();
    const bool unsaved = revision != savedRevision;
    if (recording || unsaved) {
        auto text =
            recording
                ? i18n::text("原始录制保存在\n%1\n\n", "Original recording saved to\n%1\n\n").arg(media.path)
                : QString();
        if (unsaved)
            text += i18n::text("还有未导出的修改，离开后将丢失这些修改。",
                               "Leaving will discard your unexported changes.");
        else if (lastOutput.isEmpty())
            text += i18n::text("还没有导出成片。", "You haven’t exported the video yet.");
        else
            text += i18n::text("删除原始录制不会影响已导出的文件。",
                               "Deleting the original recording will keep your exports intact.");
        QMessageBox message(QMessageBox::Question, i18n::text("返回录制台", "Back to recorder"), text,
                            QMessageBox::NoButton, this);
        message.setTextFormat(Qt::PlainText);
        auto stay = message.addButton(i18n::text("继续剪辑", "Keep editing"), QMessageBox::RejectRole);
        auto leave = message.addButton(recording ? i18n::text("保留原片", "Keep original")
                                                 : i18n::text("离开", "Leave"),
                                       QMessageBox::AcceptRole);
        QPushButton *discard = recording ? message.addButton(i18n::text("删除原片", "Delete original"),
                                                             QMessageBox::DestructiveRole)
                                         : nullptr;
        message.setDefaultButton(stay);
        message.exec();
        if (message.clickedButton() == leave)
            return e->accept();
        if (discard && message.clickedButton() == discard) {
            if (!QFile::remove(media.path))
                warn(this, i18n::text("无法删除原片，请检查文件权限。",
                                      "Could not delete the original recording. Check file permissions."));
            return e->accept();
        }
        e->ignore();
        return;
    }
    e->accept();
}
