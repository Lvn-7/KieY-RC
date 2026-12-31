#include "studio.h"
#include "editor.h"
#include "exporter.h"
#include "i18n.h"
#include "ui.h"
#include <QtConcurrent>

using namespace ui;

namespace
{
constexpr int launcherWidth = 676;

// An independent top-level window keeps a taskbar entry when the launcher is hidden.
class ControlBar final : public QWidget
{
  public:
    explicit ControlBar(Recorder &owner)
        : QWidget(nullptr, Qt::Window | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint), recorder(owner)
    {
    }

  protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (recorder.busy()) {
            event->ignore();
            recorder.stop();
        } else
            event->accept();
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && windowHandle())
            windowHandle()->startSystemMove();
    }
    void changeEvent(QEvent *event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange && !isMinimized())
            setWindowOpacity(1);
    }

  private:
    Recorder &recorder;
};

QString recordingDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/KieY-RC/recordings";
}
QPoint globalPoint(QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->globalPosition().toPoint();
#else
    return event->globalPos();
#endif
}
class ModeCard final : public QPushButton
{
  public:
    explicit ModeCard(int i) : index(i)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setObjectName("mode");
    }

    QSize sizeHint() const override { return {118, 82}; }
    QSize minimumSizeHint() const override { return {86, 82}; }

  private:
    int index;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(.45);
        const bool on = isChecked();
        const QColor ink(on ? "#0667d7" : "#353b43");
        const QColor tint(on ? "#d6e9ff" : "#e9edf1");
        const QColor paper(on ? "#edf6ff" : "#ffffff");
        const auto bounds = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange) ? QPen(QColor("#438cff"), 1.5)
                                                                         : Qt::NoPen);
        p.setBrush(QColor(isDown() ? "#dae8f7" : on ? "#e7f2ff" : underMouse() ? "#f4f6f8" : "#ffffff"));
        p.drawRoundedRect(bounds, 12, 12);

        p.save();
        constexpr qreal scale = .85;
        p.translate(width() / 2.0 - 22 * scale, 13);
        p.scale(scale, scale);
        QPen outline(ink, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(outline);
        p.setBrush(tint);
        if (index == 0) {
            p.drawRoundedRect(QRectF(3, 2, 38, 26), 4, 4);
            p.drawLine(22, 28, 22, 34);
            p.drawLine(14, 34, 30, 34);
            p.setPen(Qt::NoPen);
            p.setBrush(paper);
            p.drawRoundedRect(QRectF(7, 6, 30, 18), 1.5, 1.5);
        } else if (index == 1) {
            p.drawRoundedRect(QRectF(13, 2, 28, 22), 4, 4);
            p.setBrush(paper);
            p.drawRoundedRect(QRectF(3, 10, 30, 23), 4, 4);
            p.drawLine(3, 17, 33, 17);
            p.drawPoint(QPointF(7.5, 13.5));
            p.drawPoint(QPointF(11, 13.5));
        } else {
            outline.setDashPattern({2, 2.2});
            p.setPen(outline);
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(5, 4, 31, 25));
            outline.setStyle(Qt::SolidLine);
            p.setPen(outline);
            p.setBrush(paper);
            for (QPointF point : {QPointF(5, 4), QPointF(36, 4), QPointF(5, 29)})
                p.drawRoundedRect(QRectF(point - QPointF(2.5, 2.5), QSizeF(5, 5)), 1, 1);
            p.setBrush(ink);
            p.drawPolygon(QPolygonF({{23, 17}, {40, 24}, {32, 26}, {29, 34}}));
        }
        p.restore();
        p.setPen(ink);
        p.drawText(QRect(0, 46, width(), 25), Qt::AlignCenter, text());
    }
};

class Switch final : public QCheckBox
{
  public:
    explicit Switch(bool initial)
    {
        setChecked(initial);
        setCursor(Qt::PointingHandCursor);
        slide.setDuration(145);
        slide.setEasingCurve(QEasingCurve::OutCubic);
        connect(&slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
        connect(this, &QCheckBox::toggled, this, [this](bool on) {
            const qreal start =
                slide.state() == QAbstractAnimation::Running ? slide.currentValue().toReal() : qreal(!on);
            slide.stop();
            slide.setStartValue(start);
            slide.setEndValue(qreal(on));
            slide.start();
        });
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(text()) + 51, 36}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

  private:
    QVariantAnimation slide;
    bool hitButton(const QPoint &pt) const override { return rect().contains(pt); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(.45);
        p.setPen(QColor("#2e333a"));
        p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, text());
        const qreal t =
            slide.state() == QAbstractAnimation::Running ? slide.currentValue().toReal() : qreal(isChecked());
        QRectF track(width() - 35, height() / 2. - 10, 34, 20);
        if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
            p.setPen(QPen(QColor("#88baff"), 1.5));
            p.drawRoundedRect(track.adjusted(-2, -2, 2, 2), 13, 13);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(isChecked() ? (underMouse() ? "#0068dd" : "#087af5")
                                      : (underMouse() ? "#aab0b8" : "#c0c5cb")));
        p.drawRoundedRect(track, 11, 11);
        const QPointF knob(track.left() + 10 + 14 * t, track.center().y());
        p.setBrush(QColor(0, 0, 0, 35));
        p.drawEllipse(knob + QPointF(0, 1), 8, 8);
        p.setBrush(Qt::white);
        p.drawEllipse(knob, 8, 8);
    }
};

void setTip(QPushButton *button, const QString &tip)
{
    button->setToolTip(tip);
    button->setAccessibleName(tip);
}
} // namespace

// Keep long device names aligned with the trailing chevron and show the full name in the popup.
class DeviceBox final : public QComboBox
{
  public:
    DeviceBox(QVBoxLayout *layout, bool isMonitor) : monitor(isMonitor)
    {
        auto line = row(10);
        auto symbol = label({});
        symbol->setPixmap(icon(monitor ? "speaker" : "mic", "#4b515a").pixmap(19, 19));
        line->addWidget(symbol);
        line->addWidget(caption);
        line->addWidget(this, 1);
        layout->addLayout(line);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setMinimumContentsLength(1);
        setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);
        connect(this, &QComboBox::currentTextChanged, this, &QWidget::setToolTip);
    }

    void setDevices(const QVector<AudioSource> &devices, const QString &saved)
    {
        const auto old = count() ? currentData().toString() : saved;
        clear();
        addItem({}, QString());
        preferred = -1;
        for (const auto &d : devices) {
            if (d.monitor != monitor)
                continue;
            auto name = d.name;
            if (name.startsWith("Monitor of "))
                name.remove(0, 11);
            addItem(name, d.id);
            if (d.preferred)
                preferred = count() - 1;
        }
        setEnabled(count() > 1);
        retranslate();
        setCurrentIndex(qMax(0, findData(old)));
    }

    void retranslate()
    {
        caption->setText(monitor ? i18n::text("系统声音", "System audio")
                                 : i18n::text("麦克风", "Microphone"));
        setAccessibleName(caption->text());
        if (!count())
            return;
        setItemText(0, count() > 1 ? i18n::text("关闭", "Off")
                       : monitor   ? i18n::text("未检测到系统音源", "No audio source")
                                   : i18n::text("未检测到麦克风", "No microphone"));
        if (preferred > 0)
            setItemData(preferred, i18n::text("默认 · ", "Default · ") + itemText(preferred),
                        Qt::ToolTipRole);
    }

    // Use the same popup as the screen and window selectors, independent of the desktop's combo style.
    void showPopup() override
    {
        QMenu menu(this);
        menu.ensurePolished();
        menu.setMinimumWidth(width());
        for (int i = 0; i < count(); ++i) {
            const auto title = i == preferred ? itemData(i, Qt::ToolTipRole).toString() : itemText(i);
            QString text = menu.fontMetrics().elidedText(title, Qt::ElideMiddle, 430);
            // Allow for the check mark and menu padding on both sides.
            menu.setMinimumWidth(qMax(menu.minimumWidth(), menu.fontMetrics().horizontalAdvance(text) + 60));
            auto action = menu.addAction(text.replace("&", "&&"));
            action->setData(i);
            action->setToolTip(title);
            if (i == currentIndex()) {
                action->setIcon(ui::icon("check", "#087af5"));
                menu.setActiveAction(action);
            }
        }
        menu.setToolTipsVisible(true);
        auto selected = menu.exec(mapToGlobal(QPoint(0, height() + 3)));
        if (selected) {
            setCurrentIndex(selected->data().toInt());
            emit activated(currentIndex());
        }
        hidePopup();
    }

  private:
    QLabel *caption = label({});
    const bool monitor;
    int preferred = -1;

    void paintEvent(QPaintEvent *) override
    {
        QStylePainter p(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        p.drawComplexControl(QStyle::CC_ComboBox, option);
        const auto area = rect().adjusted(9, 0, -29, 0);
        p.setPen(QColor(!isEnabled() ? "#898e96" : currentIndex() == 0 ? "#606670" : "#242830"));
        p.drawText(area, Qt::AlignRight | Qt::AlignVCenter,
                   fontMetrics().elidedText(currentText(), Qt::ElideMiddle, area.width()));
    }
};

Studio::Studio() : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint)
{
    i18n::setEnglish(settings.value("language").toString() == "en");
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowTitle("KieY-RC");
    auto screen = QGuiApplication::primaryScreen();
    setFixedWidth(qBound(600, screen->availableGeometry().width() - 24, launcherWidth));
    auto shell = new QFrame;
    shell->setObjectName("launcher");
    QFile sheet(":/launcher.qss");
    if (sheet.open(QIODevice::ReadOnly))
        shell->setStyleSheet(QString::fromUtf8(sheet.readAll()));
    auto outer = column();
    outer->addWidget(shell);
    setLayout(outer);
    auto layout = column(14);
    layout->setContentsMargins(18, 14, 18, 18);
    shell->setLayout(layout);

    auto head = row(4);
    head->setContentsMargins(2, 0, 0, 0);
    auto logo = label({});
    logo->setPixmap(QIcon(":/mark.svg").pixmap(28, 28));
    head->addWidget(logo);
    head->addSpacing(3);
    head->addWidget(label("KieY-RC", "brand"));
    head->addStretch();
    auto language = button({}, "language", "globe");
    language->setIconSize({17, 17});
    head->addWidget(language);
    head->addSpacing(4);
    auto file = button({}, "openEditor");
    file->setIcon(icon("editFile", "#373d45"));
    file->setIconSize({19, 19});
    head->addWidget(file);
    head->addSpacing(5);
    head->addWidget(separator(18));
    head->addSpacing(4);
    auto minimize = tool("minus", {});
    auto quit = tool("close", {});
    minimize->setIcon(icon("minus", "#464c56"));
    quit->setIcon(icon("close", "#464c56"));
    quit->setObjectName("exit");
    head->addWidget(minimize);
    head->addWidget(quit);
    layout->addLayout(head);
    connect(file, &QPushButton::clicked, this, [this, file] {
        auto path = QFileDialog::getOpenFileName(
            this, file->text(),
            settings.value("folder", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
                .toString(),
            i18n::text("视频", "Video") + " (*.mp4 *.mkv *.mov *.webm *.avi *.m4v *.gif);;" +
                i18n::text("所有文件", "All files") + " (*)");
        if (!path.isEmpty())
            open(path);
    });
    connect(minimize, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(quit, &QPushButton::clicked, this, &QWidget::close);

    auto panelBody = panel();
    auto grid = new QGridLayout(panelBody);
    grid->setContentsMargins(10, 10, 18, 10);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(0);
    grid->setColumnStretch(0, 1);
    grid->setColumnMinimumWidth(2, 182);
    grid->setRowMinimumHeight(2, 8);
    grid->addWidget(separator(), 0, 1, 4, 1);
    layout->addWidget(panelBody);

    auto source = new QWidget;
    auto sourceLayout = column(4);
    sourceLayout->setContentsMargins(0, 0, 0, 6);
    source->setLayout(sourceLayout);
    auto choose = row(8);
    modes = new QButtonGroup(this);
    for (int i = 0; i < 3; ++i) {
        auto card = new ModeCard(i);
        modes->addButton(card, i);
        choose->addWidget(card, 1);
        connect(card, &QPushButton::clicked, this, [this, i] { selectMode(i); });
    }
    sourceLayout->addLayout(choose);
    auto selection = row(0);
    details = button({}, "sourceDetails");
    details->setIconSize({18, 18});
    details->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    connect(details, &QPushButton::clicked, this, [this] { selectMode(mode); });
    auto previous = button({}, "lastArea");
    previous->setIcon(icon("history", "#59616e"));
    connect(previous, &QPushButton::clicked, this, [this] {
        for (auto s : QGuiApplication::screens())
            if (last.isValid() && Desktop::pixels(s).contains(last))
                return select(2, last);
        warn(this, i18n::text("还没有可用的框选记录，请先框选一个区域。",
                              "No saved region is available. Select a region first."));
    });
    selection->addWidget(details, 1);
    selection->addWidget(previous);
    sourceLayout->addLayout(selection);
    grid->addWidget(source, 0, 0);
    auto boundary = row();
    boundary->setContentsMargins(8, 0, 8, 0);
    boundary->addWidget(divider());
    grid->addLayout(boundary, 1, 0);
    last = settings.value("lastArea").toRect();
    select(0, Desktop::pixels(screen), screen->name());

    auto audio = new QWidget;
    auto audioLayout = row(10);
    audioLayout->setContentsMargins(8, 0, 6, 0);
    audio->setLayout(audioLayout);
    auto devices = column(4);
    systemAudio = new DeviceBox(devices, true);
    mic = new DeviceBox(devices, false);
    audioLayout->addLayout(devices, 1);
    audioLayout->addWidget(separator(56));
    refresh = tool("refresh", {});
    refresh->setObjectName("refreshAudio");
    refresh->setIcon(icon("refresh", "#444b56"));
    refresh->setFocusPolicy(Qt::TabFocus);
    audioLayout->addWidget(refresh);
    auto turn = new QVariantAnimation(refresh);
    turn->setDuration(430);
    turn->setStartValue(0.);
    turn->setEndValue(360.);
    turn->setEasingCurve(QEasingCurve::OutCubic);
    connect(turn, &QVariantAnimation::valueChanged, refresh, [this](const QVariant &angle) {
        QPixmap pixmap(64, 64);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.translate(32, 32);
        painter.rotate(angle.toReal());
        icon("refresh", "#444b56").paint(&painter, -32, -32, 64, 64);
        painter.end();
        refresh->setIcon(QIcon(pixmap));
    });
    connect(refresh, &QPushButton::clicked, this, [this, turn] {
        turn->start();
        audioDevices();
    });
    grid->addWidget(audio, 3, 0);

    auto options = column(5);
    options->setContentsMargins(0, 3, 0, 6);
    auto frameRate = row(8);
    auto rateLabel = label({});
    frameRate->addWidget(rateLabel);
    frameRate->addStretch();
    fps = number(1, 120, settings.value("captureFps", 30).toInt(), " fps");
    fps->setFixedWidth(94);
    frameRate->addWidget(fps);
    options->addLayout(frameRate);

    auto addSwitch = [&](const char *id, const QString &key) {
        auto toggle = new Switch(settings.value(key, true).toBool());
        toggle->setObjectName(id);
        connect(toggle, &QCheckBox::toggled, this, [this, key](bool on) { settings.setValue(key, on); });
        toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        options->addWidget(toggle);
        return toggle;
    };
    auto cursor = addSwitch("cursorSwitch", "cursor");
    auto timer = addSwitch("countdownSwitch", "countdown");
    grid->addLayout(options, 0, 2);
    grid->addWidget(divider(), 1, 2);
    go = button({}, "record");
    go->setIcon(QIcon(":/capture.svg"));
    go->setIconSize({21, 21});
    grid->addWidget(go, 3, 2, Qt::AlignVCenter);
    connect(go, &QPushButton::clicked, this, &Studio::begin);
    lockable = {language, file, source, audio, rateLabel, fps, cursor, timer};
    if (!desktop.available()) {
        source->setEnabled(false);
        go->setEnabled(false);
        go->setIcon({});
    }
    controls = new ControlBar(recorder);
    controls->setAttribute(Qt::WA_TranslucentBackground);
    auto padding = column();
    controls->setLayout(padding);
    auto bar = new QFrame;
    bar->setObjectName("shell");
    padding->addWidget(bar);
    auto tools = row(10);
    tools->setContentsMargins(14, 9, 12, 9);
    bar->setLayout(tools);
    auto dot = label({});
    dot->setPixmap(icon("record", "#ff687a").pixmap(22, 22));
    tools->addWidget(dot);
    clock = label("00:00", "time");
    tools->addWidget(clock);
    pauseButton = tool("pause", {});
    auto stop = button({}, "danger", "stop");
    tools->addWidget(pauseButton);
    tools->addWidget(stop);
    connect(pauseButton, &QPushButton::clicked, this, &Studio::pause);
    connect(stop, &QPushButton::clicked, &recorder, &Recorder::stop);

    // Keep the existing widgets and their live state while switching languages.
    auto qtBase = new QTranslator(this);
    const auto retranslate = [=] {
        if (i18n::isEnglish()) {
            qApp->removeTranslator(qtBase);
        } else {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const auto path = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
            const auto path = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
            if (!qtBase->isEmpty() || qtBase->load("qtbase_zh_CN", path))
                qApp->installTranslator(qtBase);
        }
        language->setText(i18n::text(" English", " 简体中文"));
        setTip(language, i18n::text("切换到英文", "Switch to Simplified Chinese"));
        file->setText(i18n::text("打开视频进入剪辑", "Open video to edit"));
        setTip(minimize, i18n::text("最小化", "Minimize"));
        setTip(quit, i18n::text("退出", "Quit"));
        modes->button(0)->setText(i18n::text("全屏录制", "Full screen"));
        modes->button(1)->setText(i18n::text("指定窗口", "Window"));
        modes->button(2)->setText(i18n::text("框选区域", "Region"));
        previous->setText(i18n::text(" 上次区域", " Last region"));
        previous->setToolTip(i18n::text("恢复上次框选的范围", "Restore the last selected region"));
        updateDetails();
        systemAudio->retranslate();
        mic->retranslate();
        setTip(refresh, i18n::text("刷新音频设备", "Refresh audio devices"));
        rateLabel->setText(i18n::text("录制帧率", "Frame rate"));
        fps->setAccessibleName(rateLabel->text());
        cursor->setText(i18n::text("录制鼠标指针", "Show cursor"));
        timer->setText(i18n::text("倒计时 3 秒", "Countdown (3 s)"));
        timer->setToolTip(i18n::text("开始前倒计时 3 秒", "Count down for 3 seconds before recording"));
        updateRecordButton();
        controls->setWindowTitle(i18n::text("KieY-RC · 录制中", "KieY-RC · Recording"));
        setTip(pauseButton,
               i18n::text("暂停 / 继续", "Pause / resume") + (desktop.hasPauseKey ? "  Ctrl + Alt + P" : ""));
        stop->setText(i18n::text(" 结束", " Stop"));
    };
    retranslate();
    connect(language, &QPushButton::clicked, this, [this, retranslate] {
        i18n::setEnglish(!i18n::isEnglish());
        settings.setValue("language", i18n::isEnglish() ? "en" : "zh_CN");
        retranslate();
    });
    audioDevices();

    auto tick = new QTimer(this);
    tick->setInterval(200);
    connect(tick, &QTimer::timeout, this, [this] {
        clock->setText(timecode((prior + (elapsed.isValid() ? elapsed.elapsed() : 0)) / 1000.));
    });
    connect(&recorder, &Recorder::started, this, [this, tick] {
        prior = 0;
        elapsed.start();
        tick->start();
        pauseButton->setEnabled(true);
    });
    connect(&recorder, &Recorder::paused, this, [this] {
        if (elapsed.isValid())
            prior += elapsed.elapsed();
        elapsed.invalidate();
        pauseButton->setIcon(icon("play"));
        pauseButton->setEnabled(true);
        controls->setWindowTitle(i18n::text("KieY-RC · 已暂停", "KieY-RC · Paused"));
    });
    connect(&recorder, &Recorder::resumed, this, [this] {
        elapsed.start();
        pauseButton->setIcon(icon("pause"));
        pauseButton->setEnabled(true);
        controls->setWindowTitle(i18n::text("KieY-RC · 录制中", "KieY-RC · Recording"));
    });
    connect(&recorder, &Recorder::canceled, this, [this, tick] {
        tick->stop();
        controls->hide();
        idle();
    });
    connect(&recorder, &Recorder::finished, this, [this, tick](const QString &path) {
        tick->stop();
        controls->hide();
        open(path, true);
    });
    connect(&recorder, &Recorder::failed, this, [this, tick](QString message) {
        tick->stop();
        controls->hide();
        idle();
        warn(this, message);
    });
    connect(&desktop, &Desktop::pauseKey, this, &Studio::pause);
    connect(&desktop, &Desktop::recordKey, this, [this] {
        if (pending) {
            pending = false;
            controls->hide();
            idle();
        } else if (recorder.busy())
            recorder.stop();
        else if (!QApplication::activeModalWidget() && !QApplication::activePopupWidget() && isVisible() &&
                 go->isEnabled())
            begin();
    });
    connect(&countdown, &QTimer::timeout, this, [this] {
        if (--remaining <= 0) {
            countdown.stop();
            startCapture();
        } else
            updateRecordButton();
    });
    auto escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(escape, &QShortcut::activated, this, [this] {
        if (countdown.isActive())
            idle();
    });
    adjustSize();
    move(screen->availableGeometry().center() - rect().center());
}

Studio::~Studio()
{
    delete controls;
}

void Studio::mousePressEvent(QMouseEvent *e)
{
    dragOffset = globalPoint(e) - frameGeometry().topLeft();
}
void Studio::mouseMoveEvent(QMouseEvent *e)
{
    if (e->buttons() & Qt::LeftButton)
        move(globalPoint(e) - dragOffset);
}
void Studio::closeEvent(QCloseEvent *e)
{
    if (recorder.busy()) {
        e->ignore();
        recorder.stop();
        return;
    }
    qApp->quit();
}

void Studio::audioDevices()
{
    // Wait for the remembered devices before allowing a recording to start.
    go->setEnabled(false);
    refresh->setEnabled(false);
    auto watcher = new QFutureWatcher<QVector<AudioSource>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        const auto devices = watcher->result();
        watcher->deleteLater();
        systemAudio->setDevices(devices, settings.value("system").toString());
        mic->setDevices(devices, settings.value("mic").toString());
        refresh->setEnabled(true);
        go->setEnabled(desktop.available());
    });
    watcher->setFuture(QtConcurrent::run(&Recorder::sources));
}

void Studio::select(int index, QRect rect, QString name, quintptr id)
{
    mode = index;
    modes->button(mode)->setChecked(true);
    windowId = id;
    area = rect;
    sourceName = name;
    updateDetails();
    if (index == 2) {
        last = area;
        settings.setValue("lastArea", area);
    }
}

void Studio::updateDetails()
{
    const bool compact = width() < launcherWidth;
    auto name = sourceName;
    if (mode == 0 && QGuiApplication::screens().size() == 1)
        name = i18n::text("主显示器", compact ? "Display" : "Main display");
    else if (mode == 2)
        name = i18n::text("自定义区域", compact ? "Region" : "Custom region");
    details->setIcon(icon(QStringList{"display", "window", "area"}.at(mode), "#687180"));
    // Shorten the gap before cutting into the source name on smaller displays.
    const int nameWidth = qMax(68, (i18n::isEnglish() ? 106 : 122) - (launcherWidth - width()));
    QString info =
        QString(compact ? "  %1  ·  %2" : "  %1    ·    %2")
            .arg(details->fontMetrics().elidedText(name, Qt::ElideMiddle, nameWidth), pixels(area.size()));
    details->setText(info.replace("&", "&&"));
    details->setToolTip(name +
                        i18n::text("\n位置 %1, %2 · 点击重新选择", "\nPosition %1, %2 · Click to reselect")
                            .arg(area.x())
                            .arg(area.y()));
}

void Studio::selectMode(int index)
{
    modes->button(mode)->setChecked(true);
    if (countdown.isActive())
        return;
    if (index == 2) {
        hide();
        QTimer::singleShot(180, this, [this] {
            Desktop::pickArea([this](QRect r) {
                if (r.isValid())
                    select(2, r);
                idle();
            });
        });
        return;
    }
    QMenu menu(details);
    if (index == 0) {
        const auto screens = QGuiApplication::screens();
        for (auto screen : screens) {
            auto r = Desktop::pixels(screen);
            auto name = screen->name();
            if (screens.size() == 1)
                return select(0, r, name);
            menu.addAction(name + "     " + pixels(r.size()), this, [this, name, r] { select(0, r, name); });
        }
    } else {
        for (const auto &w : desktop.windows()) {
            menu.addAction(fontMetrics().elidedText(w.title, Qt::ElideMiddle, 350) + "    " +
                               pixels(w.rect.size()),
                           this, [this, w] { select(1, w.rect, w.title, w.id); });
        }
        if (menu.isEmpty()) {
            warn(this, i18n::text("没有可录制的窗口，请先打开目标窗口。",
                                  "No windows available. Open the window you want to record first."));
            return;
        }
    }
    menu.exec(QCursor::pos());
}

void Studio::updateRecordButton()
{
    if (!desktop.available()) {
#ifdef Q_OS_WIN
        go->setText(i18n::text("桌面录制不可用", "Screen capture unavailable"));
#else
        go->setText(i18n::text("录制需 Xorg 会话", "Requires Xorg"));
#endif
    } else if (countdown.isActive())
        go->setText(i18n::text("  %1 秒后录制 · 取消", "  %1 s · Cancel").arg(remaining));
    else
        go->setText(i18n::text("  开始录制", "  Start recording"));
}

void Studio::begin()
{
    if (countdown.isActive()) {
        idle();
        return;
    }
    if (recorder.busy() || pending || !desktop.available())
        return;
    if (windowId) {
        QRect current;
        for (auto w : desktop.windows())
            if (w.id == windowId)
                current = w.rect;
        if (!current.isValid()) {
            warn(this, i18n::text("目标窗口已关闭或最小化，请重新选择。",
                                  "The window was closed or minimized. Select a window again."));
            return;
        }
        area = current;
    } else {
        bool valid = false;
        for (auto s : QGuiApplication::screens())
            valid |= Desktop::pixels(s).contains(area);
        if (!valid) {
            warn(this, i18n::text("屏幕布局已改变，请重新选择录制区域。",
                                  "The display layout changed. Select the recording area again."));
            return;
        }
    }
    if (!settings.value("countdown", true).toBool()) {
        startCapture();
        return;
    }
    remaining = 3;
    countdown.start(1000);
    updateRecordButton();
    for (auto widget : lockable)
        widget->setEnabled(false);
}

void Studio::startCapture()
{
    pending = true;
    Capture c;
    c.rect = area;
    c.window = windowId;
    c.fps = fps->value();
    c.system = systemAudio->currentData().toString();
    c.mic = mic->currentData().toString();
    c.cursor = settings.value("cursor", true).toBool();
    c.path = recordingDirectory() + "/" + clockName() + ".mkv";
    settings.setValue("system", c.system);
    settings.setValue("mic", c.mic);
    settings.setValue("captureFps", c.fps);
    hide();
    controls->setEnabled(false);
    showControls();
    QTimer::singleShot(300, this, [this, c] {
        if (!pending)
            return;
        pending = false;
        controls->setEnabled(true);
        recorder.start(c);
    });
}

void Studio::showControls()
{
    clock->setText("00:00");
    pauseButton->setIcon(icon("pause"));
    pauseButton->setEnabled(false);
    controls->adjustSize();
    controls->setWindowOpacity(1);
    controls->setWindowTitle(i18n::text("KieY-RC · 录制中", "KieY-RC · Recording"));
    for (auto screen : QGuiApplication::screens()) {
        QRect r = screen->availableGeometry().adjusted(12, 12, -12, -12);
        for (auto pos : {r.topRight() - QPoint(controls->width(), 0),
                         r.bottomRight() - QPoint(controls->width(), controls->height()), r.topLeft(),
                         r.bottomLeft() - QPoint(0, controls->height())}) {
            QRect visible(pos, controls->size());
            QRect native(Desktop::pixels(screen).topLeft() +
                             (pos - screen->geometry().topLeft()) * screen->devicePixelRatio(),
                         visible.size() * screen->devicePixelRatio());
            if (!area.intersects(native)) {
                controls->move(pos);
                controls->showNormal();
                return;
            }
        }
    }
    controls->move(QGuiApplication::primaryScreen()->availableGeometry().center() -
                   controls->rect().center());
    // Without a window manager a minimized window would still be captured by X11.
    if (!desktop.hasWindowManager() && desktop.hasRecordKey) {
        controls->hide();
        return;
    }
    controls->setWindowOpacity(0);
    controls->showMinimized();
}

void Studio::pause()
{
    if (!recorder.busy() || !pauseButton->isEnabled())
        return;
    pauseButton->setEnabled(false);
    if (recorder.isPaused())
        recorder.resume();
    else
        recorder.pause();
}

void Studio::idle()
{
    countdown.stop();
    if (desktop.available()) {
        for (auto widget : lockable)
            widget->setEnabled(true);
        updateRecordButton();
    }
    setEnabled(true);
    showNormal();
    raise();
    activateWindow();
}

void Studio::open(QString file, bool recording)
{
    setEnabled(false);
    auto watcher = new QFutureWatcher<QPair<Media, QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, recording, file] {
        auto result = watcher->result();
        watcher->deleteLater();
        if (result.first.path.isEmpty()) {
            idle();
            warn(this,
                 result.second +
                     (recording ? i18n::text("\n原始录制已保留在 ", "\nOriginal recording saved to ") + file
                                : ""));
            return;
        }
        auto editor = new Editor(result.first, recording);
        editor->setAttribute(Qt::WA_DeleteOnClose);
        connect(editor, &QObject::destroyed, this, [this] { idle(); });
        hide();
        editor->show();
        editor->activateWindow();
    });
    watcher->setFuture(QtConcurrent::run([file] {
        QString error;
        auto media = probeMedia(file, &error);
        return qMakePair(media, error);
    }));
}
