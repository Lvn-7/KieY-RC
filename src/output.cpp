#include "output.h"
#include "edits.h"
#include "i18n.h"
#include "ui.h"
#include <cmath>

using namespace ui;

namespace
{
QPushButton *formatCard(const QString &title, const QString &subtitle, const QString &iconName)
{
    struct FormatButton final : QPushButton {
        QSize sizeHint() const override { return {200, 74}; }
        QSize minimumSizeHint() const override { return sizeHint(); }
    };
    auto card = new FormatButton;
    card->setAutoDefault(false);
    card->setCursor(Qt::PointingHandCursor);
    card->setCheckable(true);
    card->setAccessibleName(title);
    auto line = row(11);
    line->setContentsMargins(16, 8, 15, 8);
    card->setLayout(line);
    auto symbol = label({});
    symbol->setPixmap(icon(iconName, "#087af5").pixmap(28, 28));
    line->addWidget(symbol);
    auto captions = column(1);
    captions->addWidget(label(title, "strong"));
    captions->addWidget(label(subtitle, "small"));
    line->addLayout(captions, 1);
    auto check = label({});
    check->setPixmap(icon("check", "#087af5").pixmap(19, 19));
    check->hide();
    line->addWidget(check);
    for (auto caption : card->findChildren<QLabel *>())
        caption->setAttribute(Qt::WA_TransparentForMouseEvents);
    QObject::connect(card, &QPushButton::toggled, check, &QLabel::setVisible);
    return card;
}

QString estimatedSize(const Output &out, double seconds, const Media &media)
{
    // Heuristic ranges only. Static slides often compress far better than video.
    const double pixels = double(out.size.width()) * out.size.height() * out.fps * seconds;
    const double audio = !out.gif && out.audio ? seconds * 160000 / 8 : 0;
    const double bytes =
        pixels / 8 * (out.gif ? std::log2(out.colors) * .12 : .055 * std::exp2((22 - out.crf) / 6.));
    // Low input bitrates are common in slide demos with a stationary background.
    const double inputBits = QFileInfo(media.path).size() * 8. / media.duration;
    const double bpp = (inputBits - media.audio.size() * 160000.) /
                       (double(media.size.width()) * media.size.height() * media.fps);
    const double complexity = qBound(.06, bpp / .09, 1.8);
    const double adjusted = bytes * std::pow(complexity, out.gif ? 1.5 : .8);
    const double low = audio + adjusted * .25, high = audio + adjusted * 3.;
    const int unit = high >= 1e9 ? 3 : high >= 1e6 ? 2 : 1;
    const double divisor = std::pow(1000., unit);
    const auto value = [=](double size) { return QString::number(qMax(.1, size / divisor), 'f', 1); };
    return i18n::text("预计 %1 – %2 %3", "Est. %1 – %2 %3")
        .arg(value(low), value(high), QStringList{"", "KB", "MB", "GB"}[unit]);
}
} // namespace

// Keep separate controls for each format so switching never resets user changes.
class OutputDialog::Options : public QFrame
{
  public:
    Options(OutputDialog *dialog, bool gif)
        : gif(gif), original(dialog->edit.crop.isEmpty() ? dialog->media.size : dialog->edit.crop.size()),
          key(gif ? "export/gif/" : "export/mp4/")
    {
        setObjectName("panel");
        const QSettings saved;
        const int step = gif ? 1 : 2;
        const int longest = qMax(original.width(), original.height());
        const int maximum = qMax(8192, (longest + 1) & ~1);
        w = number(step, maximum, step);
        h = number(step, maximum, step);
        w->setAccessibleName(i18n::text("宽度", "Width"));
        h->setAccessibleName(i18n::text("高度", "Height"));
        for (auto box : {w, h}) {
            box->setSingleStep(step);
            box->setToolTip(
                i18n::text("等比例调整宽高，单位为像素", "Resize in pixels while keeping the aspect ratio"));
            connect(box, qOverload<int>(&QSpinBox::valueChanged), this, [=](int v) {
                scale(double(v) / (box == w ? original.width() : original.height()));
                preset->setCurrentIndex(preset->count() - 1);
                dialog->updateEstimate();
            });
        }

        preset = new QComboBox;
        preset->addItem(i18n::text("原始尺寸", "Original"), 0);
        for (int side : {1920, 1280, 960, 640, 480})
            if (side < longest)
                preset->addItem(i18n::text("长边 %1 px", "%1 px long edge").arg(side), side);
        preset->addItem(i18n::text("自定义", "Custom"), -1);
        const int limit = saved.value(key + "side", gif ? 960 : 0).toInt();
        const int index = limit >= longest ? 0 : preset->findData(limit);
        preset->setCurrentIndex(index < 0 ? preset->count() - 1 : index);
        const int side =
            limit == -1 ? saved.value(key + "customSide", longest).toInt() : qMin(limit, longest);
        scale(side > 0 ? double(side) / longest : 1.);
        connect(preset, qOverload<int>(&QComboBox::activated), this, [=] {
            const int side = preset->currentData().toInt();
            if (side < 0) {
                w->setFocus();
                w->selectAll();
                return;
            }
            scale(side ? double(side) / longest : 1.);
            dialog->updateEstimate();
        });

        fps = number(1, gif ? 50 : 120,
                     saved.value(key + "fps", gif ? 15 : qRound(dialog->media.fps)).toInt(), " fps");
        fps->setAccessibleName(i18n::text("帧率", "Frame rate"));
        quality = new QComboBox;
        quality->setAccessibleName(gif ? i18n::text("色彩数量", "Colors")
                                       : i18n::text("视频画质", "Quality"));
        if (gif) {
            for (int c : {256, 128, 64, 32})
                quality->addItem(i18n::text("%1 色", "%1 colors").arg(c), c);
        } else {
            quality->addItem(i18n::text("高清", "High"), 18);
            quality->addItem(i18n::text("均衡", "Balanced"), 22);
            quality->addItem(i18n::text("小体积", "Smaller file"), 28);
        }
        quality->setCurrentIndex(qMax(0, quality->findData(saved.value(key + "quality").toInt())));
        const double duration = edits::length(dialog->edit);
        int tracks = 0;
        for (int i = 0; i < dialog->media.audio.size(); ++i) {
            const auto &clips = dialog->edit.audio[i];
            if (!dialog->edit.detached || (!clips.isEmpty() && clips.first().at < duration))
                ++tracks;
        }
        extra = new QCheckBox(gif          ? i18n::text("循环播放", "Loop playback")
                              : tracks > 1 ? i18n::text("混合导出两条音轨", "Mix both audio tracks")
                              : tracks     ? i18n::text("保留音频", "Include audio")
                                           : i18n::text("素材无音轨", "No audio track"));
        extra->setEnabled(gif || tracks);
        extra->setChecked(extra->isEnabled() && saved.value(key + "extra", true).toBool());

        targets = new QButtonGroup(this);
        auto compression = row(5);
        for (int mb : {0, 3, 5, 10}) {
            const auto title = mb ? QString("%1 MB").arg(mb) : i18n::text("关闭", "Off");
            auto b = button(title);
            b->setObjectName("target" + QString::number(mb));
            b->setProperty("compression", true);
            b->setAccessibleName(mb ? i18n::text("目标大小约 %1", "Target approximately %1").arg(title)
                                    : i18n::text("关闭目标大小压缩", "Disable size targeting"));
            b->setCheckable(true);
            targets->addButton(b, mb);
            compression->addWidget(b, 1);
            connect(b, &QPushButton::clicked, dialog, &OutputDialog::updateEstimate);
        }
        auto selected = targets->button(saved.value(key + "targetMB", 0).toInt());
        (selected ? selected : targets->button(0))->setChecked(true);

        auto grid = new QGridLayout(this);
        grid->setContentsMargins(16, 13, 16, 13);
        grid->setSpacing(10);
        auto dimensions = row(7);
        dimensions->addWidget(w, 1);
        dimensions->addWidget(label("×", "muted"));
        dimensions->addWidget(h, 1);
        grid->addWidget(label(i18n::text("画面尺寸", "Resolution")), 0, 0);
        grid->addWidget(preset, 0, 1);
        grid->addLayout(dimensions, 0, 2, 1, 2);
        grid->addWidget(label(i18n::text("播放帧率", "Frame rate")), 1, 0);
        grid->addWidget(fps, 1, 1);
        grid->addWidget(label(quality->accessibleName()), 1, 2, Qt::AlignRight);
        grid->addWidget(quality, 1, 3);
        grid->addWidget(label(i18n::text("压缩目标", "Target size")), 2, 0);
        grid->addLayout(compression, 2, 1, 1, 3);
        grid->addWidget(extra, 3, 0, 1, 2);
        hint = label({}, "small");
        grid->addWidget(hint, 3, 2, 1, 2, Qt::AlignRight);
        grid->setColumnStretch(1, 1);
        grid->setColumnStretch(3, 1);

        connect(fps, qOverload<int>(&QSpinBox::valueChanged), dialog, &OutputDialog::updateEstimate);
        connect(quality, qOverload<int>(&QComboBox::currentIndexChanged), dialog,
                &OutputDialog::updateEstimate);
        connect(extra, &QCheckBox::toggled, dialog, &OutputDialog::updateEstimate);
    }

    Output options() const
    {
        Output result;
        result.gif = gif;
        result.size = {w->value(), h->value()};
        result.fps = fps->value();
        result.targetMB = targets->checkedId();
        if (gif) {
            result.colors = quality->currentData().toInt();
            result.loop = extra->isChecked();
        } else {
            result.crf = quality->currentData().toInt();
            result.audio = extra->isChecked();
        }
        return result;
    }

    void updateHint()
    {
        hint->setText(!targets->checkedId() ? i18n::text("宽高等比例联动", "Aspect ratio locked")
                      : gif ? i18n::text("超出目标时等比缩小画面", "Scale down if over target")
                            : i18n::text("按时长调整码率，保持尺寸", "Adjust bitrate, keep resolution"));
    }

    void remember() const
    {
        QSettings saved;
        saved.setValue("export/gifSelected", gif);
        saved.setValue(key + "targetMB", targets->checkedId());
        saved.setValue(key + "fps", fps->value());
        saved.setValue(key + "quality", quality->currentData());
        if (extra->isEnabled())
            saved.setValue(key + "extra", extra->isChecked());
        const int limit = preset->currentData().toInt();
        saved.setValue(key + "side", limit);
        if (limit < 0)
            saved.setValue(key + "customSide", qMax(w->value(), h->value()));
    }

  private:
    const bool gif;
    const QSize original;
    const QString key;
    QSpinBox *w, *h, *fps;
    QComboBox *preset, *quality;
    QCheckBox *extra;
    QButtonGroup *targets;
    QLabel *hint;
    void scale(double factor)
    {
        const QSignalBlocker lockW(w), lockH(h);
        factor = qMin(factor, double(w->maximum()) / qMax(original.width(), original.height()));
        const int step = w->singleStep();
        w->setValue(qRound(original.width() * factor / step) * step);
        h->setValue(qRound(original.height() * factor / step) * step);
    }
};

OutputDialog::OutputDialog(const Media &m, const Edit &e, QWidget *parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint), media(m), edit(e)
{
    setWindowTitle(i18n::text("导出素材 · KieY-RC", "Export · KieY-RC"));
    setAttribute(Qt::WA_TranslucentBackground);
    auto shell = new QFrame;
    shell->setObjectName("shell");
    auto outer = column();
    setLayout(outer);
    outer->addWidget(shell);
    auto body = column(13);
    body->setContentsMargins(24, 17, 24, 22);
    shell->setLayout(body);

    auto header = row();
    header->addWidget(label(i18n::text("导出素材", "Export"), "title"));
    header->addStretch();
    header->addWidget(
        label(i18n::text("时长  ", "Duration  ") + timecode(edits::length(edit), true), "muted"));
    auto close = tool("close", i18n::text("关闭", "Close"));
    header->addWidget(close);
    body->addLayout(header);

    form = new QWidget;
    body->addWidget(form);
    auto fields = column(12);
    form->setLayout(fields);
    auto formats = row();
    auto group = new QButtonGroup(this);
    auto pages = new QStackedWidget;
    auto mp4 = formatCard(i18n::text("MP4 视频", "MP4 video"), i18n::text("H.264 编码", "H.264"), "film");
    auto gif = formatCard(i18n::text("GIF 动图", "Animated GIF"),
                          i18n::text("无声 · 可循环", "Silent · Optional loop"), "history");
    for (auto card : {mp4, gif}) {
        group->addButton(card);
        formats->addWidget(card, 1);
        auto options = new Options(this, card == gif);
        pages->addWidget(options);
        connect(card, &QPushButton::toggled, this, [=](bool selected) {
            if (!selected)
                return;
            current = options;
            pages->setCurrentWidget(current);
            suffix->setText(card == gif ? ".gif" : ".mp4");
            go->setText(card == gif ? i18n::text("  导出 GIF", "  Export GIF")
                                    : i18n::text("  导出 MP4", "  Export MP4"));
            updateEstimate();
        });
    }
    fields->addLayout(formats);
    fields->addWidget(pages);

    auto files = new QGridLayout;
    files->setHorizontalSpacing(10);
    files->setVerticalSpacing(12);
    files->setColumnStretch(1, 1);
    filename = new QLineEdit(QFileInfo(m.path).completeBaseName());
    filename->setAccessibleName(i18n::text("文件名", "File name"));
    suffix = label({}, "accent");
    suffix->setFixedWidth(40);
    files->addWidget(label(filename->accessibleName(), "muted"), 0, 0);
    files->addWidget(filename, 0, 1);
    files->addWidget(suffix, 0, 2);
    files->addWidget(label(i18n::text("保存到", "Save to"), "muted"), 1, 0);
    folderButton = button({}, "", "open");
    folderButton->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    files->addWidget(folderButton, 1, 1, 1, 2);
    fields->addLayout(files);
    const auto movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    const auto last = QSettings().value("folder", movies).toString();
    setFolder(!last.isEmpty() && QDir(last).exists() ? last : movies);
    const QFileInfo source(m.path);
    if (QDir(folder) == source.absoluteDir() && QStringList{"mp4", "gif"}.contains(source.suffix().toLower()))
        filename->setText(filename->text() + i18n::text("-剪辑", "-edited"));
    connect(folderButton, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getExistingDirectory(
            this, i18n::text("选择保存目录", "Choose export folder"), folder);
        if (!path.isEmpty())
            setFolder(path);
    });

    body->addWidget(divider());
    auto footer = row();
    estimate = label({}, "muted");
    estimate->setToolTip(
        i18n::text("目标大小为近似值，实际大小取决于时长和画面内容。",
                   "Target size is approximate. File size depends on duration and content."));
    footer->addWidget(estimate);
    progress = new QProgressBar;
    progress->setTextVisible(false);
    progress->setFixedHeight(7);
    footer->addWidget(progress, 1);
    progress->hide();
    footer->addStretch();
    cancel = button(i18n::text("取消", "Cancel"), "ghost");
    go = button({}, "primary", "export");
    footer->addWidget(cancel);
    footer->addWidget(go);
    body->addLayout(footer);
    (QSettings().value("export/gifSelected", false).toBool() ? gif : mp4)->setChecked(true);
    connect(go, &QPushButton::clicked, this, &OutputDialog::start);
    connect(close, &QPushButton::clicked, this, &OutputDialog::reject);
    connect(cancel, &QPushButton::clicked, this, &OutputDialog::reject);
    connect(&exporter, &Exporter::progress, this, [this](int value) {
        progress->setValue(value);
        estimate->setText(i18n::text("正在导出  %1%", "Exporting  %1%").arg(value));
    });
    connect(&exporter, &Exporter::finished, this, [this](const QString &path) {
        QSettings().setValue("folder", folder);
        current->remember();
        emit exported(path);
        accept();
    });
    connect(&exporter, &Exporter::canceled, this, [this] { setBusy(false); });
    connect(&exporter, &Exporter::failed, this, [this](const QString &message) {
        setBusy(false);
        warn(this, message);
    });
    // A four-digit long-edge preset needs a little more room in English.
    setFixedSize(sizeHint().expandedTo({558, 0}));
}

void OutputDialog::setFolder(const QString &path)
{
    folder = path;
    const QString home = QDir::homePath();
    const auto display = path == home || path.startsWith(home + '/') ? "~" + path.mid(home.size()) : path;
    folderButton->setText(
        "  " + folderButton->fontMetrics().elidedText(display, Qt::ElideMiddle, 365).replace("&", "&&"));
    folderButton->setToolTip(path);
}

void OutputDialog::updateEstimate()
{
    current->updateHint();
    const auto out = current->options();
    const auto duration = edits::length(edit);
    if (!out.targetMB)
        estimate->setText(estimatedSize(out, duration, media));
    else {
        const bool tight = !out.gif && out.targetMB * 8000. / duration < (out.audio ? 160 : 110);
        const auto message =
            tight ? i18n::text("目标约 %1 MB  ·  时长较长，可能超出", "Long clip  ·  May exceed %1 MB")
                  : i18n::text("目标约 %1 MB  ·  实际大小随内容变化", "Target ~%1 MB  ·  Actual size varies");
        estimate->setText(message.arg(out.targetMB));
    }
}

void OutputDialog::setBusy(bool busy)
{
    form->setDisabled(busy);
    progress->setValue(0);
    progress->setVisible(busy);
    go->setVisible(!busy);
    cancel->setText(busy ? i18n::text("停止导出", "Stop export") : i18n::text("取消", "Cancel"));
    if (busy)
        estimate->setText(i18n::text("正在导出  %1%", "Exporting  %1%").arg(0));
    else
        updateEstimate();
}

void OutputDialog::start()
{
    auto out = current->options();
    auto name = filename->text().trimmed();
    if (name.endsWith(".mp4", Qt::CaseInsensitive) || name.endsWith(".gif", Qt::CaseInsensitive))
        name.chop(4);
    if (name.isEmpty() || name.contains('/') || name == "." || name == "..") {
        filename->setFocus();
        return warn(this, i18n::text("请输入有效的文件名，保存目录请单独选择。",
                                     "Enter a valid file name and select the folder separately."));
    }
    if (folder.isEmpty() || !QDir().mkpath(folder))
        return warn(this, i18n::text("无法创建保存目录。", "Could not create the export folder."));
    out.path = QDir(folder).filePath(name + suffix->text());
    if (QFileInfo(out.path) == QFileInfo(media.path))
        return warn(this, i18n::text("不能覆盖原始素材，请修改文件名。",
                                     "Choose another name to avoid overwriting the source file."));
    if (QFileInfo::exists(out.path)) {
        QMessageBox box(QMessageBox::Question, i18n::text("确认覆盖", "Replace file"),
                        i18n::text("目标文件已存在，是否替换？", "This file already exists. Replace it?"),
                        QMessageBox::NoButton, this);
        box.setInformativeText(out.path);
        const auto replace = box.addButton(i18n::text("替换", "Replace"), QMessageBox::AcceptRole);
        box.setDefaultButton(box.addButton(i18n::text("取消", "Cancel"), QMessageBox::RejectRole));
        box.exec();
        if (box.clickedButton() != replace)
            return;
    }
    setBusy(true);
    exporter.start(media, edit, out);
}

void OutputDialog::reject()
{
    if (exporter.busy())
        exporter.cancel();
    else
        QDialog::reject();
}

void OutputDialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && windowHandle())
        windowHandle()->startSystemMove();
}
