#include "ChannelTile.h"

#include "AudioMeter.h"
#include "PreviewWidget.h"
#include "Theme.h"
#include "VtrKey.h"

#include "core/FormatCatalog.h"

#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

using namespace opticmos;

namespace {

constexpr int kFrame = 2;        // 1 px border on each side
constexpr int kMeterGap = 4;
constexpr int kTitleGap = 14;    // between title and buttons sharing a line
constexpr int kButtonGap = 4;
constexpr int kRecWidth = 96;
constexpr int kInfoWidth = 160;  // less than this is not worth showing file info in
constexpr int kTitleWidth = 170;  // room for name and badge when they share a line with the buttons

bool isTight(QSize cell) { return cell.height() < 150; }
QMargins tileMargins(bool tight) { return tight ? QMargins(6, 4, 6, 4) : QMargins(10, 8, 10, 10); }
int tileSpacing(bool tight) { return tight ? 4 : 7; }

// A label that shrinks with its tile, ending in "…" instead of forcing a width.
class ElidedLabel : public QLabel {
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setPen(palette().color(foregroundRole()));
        p.drawText(contentsRect(), static_cast<int>(alignment()) | Qt::TextSingleLine,
                   fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width()));
    }
};

QWidget* makeRow(QWidget* parent, int spacing) {
    auto* row = new QWidget(parent);
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(spacing);
    return row;
}

void setCss(QWidget* w, const QString& css) {
    if (w->styleSheet() != css) w->setStyleSheet(css);
}

QString formatElapsed(double seconds) {
    const auto total = static_cast<qint64>(seconds);
    return QStringLiteral("%1:%2:%3")
        .arg(total / 3600, 2, 10, QLatin1Char('0'))
        .arg((total / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

QString formatBytes(qint64 bytes) {
    if (bytes >= (qint64(1) << 30)) return QStringLiteral("%1 GB").arg(bytes / double(1 << 30), 0, 'f', 2);
    return QStringLiteral("%1 MB").arg(bytes / double(1 << 20), 0, 'f', 1);
}

QToolButton* iconButton(const char* icon, const QString& tip, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setObjectName(QStringLiteral("IconButton"));
    b->setIcon(QIcon(QString::fromLatin1(":/icons/%1.svg").arg(QLatin1String(icon))));
    b->setIconSize(QSize(16, 16));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QString configSummary(const ChannelConfig& cfg) {
    const VideoCodecInfo* v = FormatCatalog::findVideo(cfg.video.encoder);
    const ContainerInfo* c = FormatCatalog::findContainer(cfg.output.container);
    QString codec = v ? QString::fromStdString(v->label) : QString::fromStdString(cfg.video.encoder);
    if (v && !v->profiles.empty()) {
        const std::string& prof = cfg.video.profile.empty() ? v->defaultProfile : cfg.video.profile;
        for (const auto& p : v->profiles)
            if (p.value == prof) codec = QString::fromStdString(p.label);
    }
    QString rate;
    if (v && v->usesBitrate)
        rate = cfg.video.rateControl == RateControl::ConstantQuality
                   ? QStringLiteral(" CQ%1").arg(cfg.video.quality)
                   : QStringLiteral(" %1 Mb/s").arg(cfg.video.bitrateKbps / 1000.0, 0, 'g', 4);
    return QStringLiteral("%1%2 · %3").arg(codec, rate, c ? QString::fromStdString(c->key).toUpper() : QString());
}

QString sourceSummary(const ChannelConfig& cfg) {
    switch (cfg.source.type) {
    case SourceType::DeckLink:
        return QStringLiteral("DeckLink %1 · %2")
            .arg(cfg.source.deckLinkIndex + 1)
            .arg(cfg.source.deckLinkMode == "auto" ? QStringLiteral("auto") : QString::fromStdString(cfg.source.deckLinkMode));
    case SourceType::Stream: {
        QString url = QString::fromStdString(cfg.source.url);
        const int at = url.indexOf(QLatin1Char('@'));
        const int scheme = url.indexOf(QStringLiteral("://"));
        if (at > scheme && scheme >= 0) url = url.left(scheme + 3) + url.mid(at + 1);  // hide credentials
        return url.length() > 42 ? url.left(40) + QStringLiteral("…") : url;
    }
    case SourceType::TestPattern: return QStringLiteral("Test pattern");
    }
    return {};
}

} // namespace

ChannelTile::ChannelTile(Channel* channel, QWidget* parent) : QFrame(parent), channel_(channel) {
    setObjectName(QStringLiteral("ChannelTile"));

    header_ = makeRow(this, 8);
    name_ = new ElidedLabel(header_);
    name_->setObjectName(QStringLiteral("TileName"));
    source_ = new ElidedLabel(header_);
    source_->setObjectName(QStringLiteral("TileSource"));
    source_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // only what the name leaves over
    pill_ = new QLabel(header_);
    pill_->setObjectName(QStringLiteral("StatePill"));
    pill_->setAlignment(Qt::AlignCenter);
    auto* header = static_cast<QHBoxLayout*>(header_->layout());
    header->addWidget(name_);
    header->addWidget(source_, 1);
    header->addWidget(pill_, 0, Qt::AlignVCenter);

    preview_ = new PreviewWidget(this);
    meter_ = new AudioMeter(this);

    timeRow_ = makeRow(this, 8);
    elapsed_ = new QLabel(QStringLiteral("00:00:00"), timeRow_);
    elapsed_->setObjectName(QStringLiteral("TileElapsed"));
    QFont mono(theme::monoFontFamily());
    mono.setPointSizeF(15);
    elapsed_->setFont(mono);
    summary_ = new ElidedLabel(timeRow_);
    summary_->setObjectName(QStringLiteral("TileInfo"));
    summary_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* time = static_cast<QHBoxLayout*>(timeRow_->layout());
    time->addWidget(elapsed_);
    time->addWidget(summary_, 1);

    infoRow_ = makeRow(this, 8);
    info_ = new QLabel(infoRow_);
    info_->setObjectName(QStringLiteral("TileInfo"));
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // text is elided to the width it gets
    warning_ = new ElidedLabel(infoRow_);
    warning_->setObjectName(QStringLiteral("TileWarning"));
    auto* info = static_cast<QHBoxLayout*>(infoRow_->layout());
    info->addWidget(info_, 1);
    info->addWidget(warning_);

    buttons_ = makeRow(this, kButtonGap);
    rec_ = new VtrKey(tr("REC"), VtrKey::Glyph::Record, VtrKey::Label::OnKey, buttons_);
    elapsedSmall_ = new QLabel(QStringLiteral("00:00:00"), buttons_);
    elapsedSmall_->setObjectName(QStringLiteral("TileElapsedSmall"));
    mono.setPointSizeF(13);
    elapsedSmall_->setFont(mono);
    elapsedSmall_->setContentsMargins(6, 0, 0, 0);
    infoSmall_ = new ElidedLabel(buttons_);
    infoSmall_->setObjectName(QStringLiteral("TileInfo"));
    infoSmall_->setContentsMargins(10, 0, 10, 0);
    infoSmall_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // whatever the buttons leave over
    input_ = iconButton("power", tr("Start / stop input"), buttons_);
    folder_ = iconButton("folder", tr("Open recordings folder"), buttons_);
    edit_ = iconButton("settings", tr("Channel settings"), buttons_);
    remove_ = iconButton("trash", tr("Remove channel"), buttons_);
    auto* buttons = static_cast<QHBoxLayout*>(buttons_->layout());
    buttons->addWidget(rec_);
    buttons->addWidget(elapsedSmall_);
    buttons->addWidget(infoSmall_, 100);
    buttons->addStretch(1);  // keeps the icons right-aligned when infoSmall_ is hidden
    buttons->addWidget(input_);
    buttons->addWidget(folder_);
    buttons->addWidget(edit_);
    buttons->addWidget(remove_);

    arrangement_.detail = Detail::Full;
    rebuildLayout(false);

    connect(rec_, &VtrKey::clicked, this, [this] { emit recordToggled(channel_); });
    connect(input_, &QToolButton::clicked, this, [this] { emit inputToggled(channel_); });
    connect(folder_, &QToolButton::clicked, this, [this] { emit openFolderRequested(channel_); });
    connect(edit_, &QToolButton::clicked, this, [this] { emit editRequested(channel_); });
    connect(remove_, &QToolButton::clicked, this, [this] { emit removeRequested(channel_); });

    refreshStatus();
}

int ChannelTile::meterWidth() const { return meter_->sizeHint().width(); }

ChannelTile::Arrangement ChannelTile::bestArrangement(QSize cell, int meterWidth) const {
    ensurePolished();  // stylesheet fonts and paddings change the sizes below
    const bool tight = isTight(cell);
    const QMargins m = tileMargins(tight);
    const int gap = tileSpacing(tight);
    const int innerW = cell.width() - m.left() - m.right() - kFrame;
    const int innerH = cell.height() - m.top() - m.bottom() - kFrame;

    const int title = std::max(name_->sizeHint().height(), pill_->sizeHint().height());
    const int timer = elapsed_->sizeHint().height();
    const int file = info_->sizeHint().height();
    const int buttons = std::max(rec_->sizeHint().height(), input_->sizeHint().height());

    struct Option {
        Detail detail;
        double weight;
        int rows;  // height of the rows around the video, with their gaps
        int minWidth;
    };
    // One line loses nothing when it is wide enough for everything.
    const int everythingW = kTitleWidth + kTitleGap + kRecWidth + elapsedSmall_->sizeHint().width() + kInfoWidth +
                            4 * input_->sizeHint().width() + 6 * kButtonGap;
    const Option options[] = {
        {Detail::Full, 1.0, title + timer + file + buttons + 4 * gap, 0},
        {Detail::Compact, 0.85, title + buttons + 2 * gap, 0},
        {Detail::BottomLine, innerW >= everythingW ? 0.85 : 0.74, std::max(title, buttons) + gap, kTitleWidth + kTitleGap + kRecWidth},
        {Detail::TitleOnly, 0.5, title + gap, 0},
    };
    Arrangement best;
    for (const Option& o : options) {
        if (innerW < o.minWidth) continue;
        const int video = std::min((innerW - meterWidth - kMeterGap) * 9 / 16, innerH - o.rows);
        if (video * o.weight > best.score) best = {o.detail, video * o.weight};
    }
    return best;
}

void ChannelTile::rebuildLayout(bool tight) {
    tight_ = tight;
    const Detail d = arrangement_.detail;
    timeRow_->setVisible(d == Detail::Full);
    infoRow_->setVisible(d == Detail::Full);
    buttons_->setVisible(d != Detail::TitleOnly);

    delete layout();  // frees the nested layouts too; the widgets stay
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(tileMargins(tight));
    root->setSpacing(tileSpacing(tight));
    auto* video = new QHBoxLayout;
    video->setSpacing(kMeterGap);
    video->addWidget(preview_, 1);
    video->addWidget(meter_);

    if (d == Detail::BottomLine) {
        auto* line = new QHBoxLayout;
        line->setSpacing(kTitleGap);
        line->addWidget(header_, 1);
        line->addWidget(buttons_, 3);
        root->addLayout(video, 1);
        root->addLayout(line);
    } else {
        root->addWidget(header_);
        root->addLayout(video, 1);
        root->addWidget(timeRow_);
        root->addWidget(infoRow_);
        root->addWidget(buttons_);
    }
}

void ChannelTile::arrange(const QRect& cell, const Arrangement& a) {
    const bool tight = isTight(cell.size());
    const bool rebuild = a.detail != arrangement_.detail || tight != tight_;
    arrangement_ = a;
    if (rebuild) rebuildLayout(tight);

    // Give up the file info, the icons, then the small timer, as their row gets too narrow.
    const QMargins m = tileMargins(tight);
    int rowW = cell.width() - m.left() - m.right() - kFrame;
    const bool oneLine = a.detail == Detail::BottomLine;
    const int titleW = std::max(kTitleWidth, rowW / 4);
    header_->setMinimumWidth(oneLine ? titleW : 0);
    header_->setMaximumWidth(oneLine ? titleW : QWIDGETSIZE_MAX);
    if (oneLine) rowW -= titleW + kTitleGap;
    const bool timerInRow = a.detail == Detail::Compact || oneLine;
    const int timerW = elapsedSmall_->sizeHint().width() + kButtonGap;
    const int iconsW = 4 * (input_->sizeHint().width() + kButtonGap);
    const bool icons = rowW >= kRecWidth + iconsW;
    const bool timer = timerInRow && rowW >= kRecWidth + timerW + (icons ? iconsW : 0);
    for (QToolButton* b : {input_, folder_, edit_, remove_}) b->setVisible(icons);
    elapsedSmall_->setVisible(timer);
    infoSmall_->setVisible(timer && icons && rowW >= kRecWidth + timerW + iconsW + kInfoWidth);
    rec_->setMinimumWidth(std::clamp(rowW, 0, kRecWidth));

    setGeometry(cell);
    if (rebuild) refreshStatus();  // some texts depend on which rows are shown
}

void ChannelTile::contextMenuEvent(QContextMenuEvent* e) {
    QMenu menu(this);
    const QIcon recIcon(channel_->isRecording() ? QStringLiteral(":/icons/stop.svg") : QStringLiteral(":/icons/record.svg"));
    menu.addAction(recIcon, rec_->text(), this, [this] { emit recordToggled(channel_); })->setEnabled(rec_->isEnabled());
    menu.addSeparator();
    menu.addAction(input_->icon(), input_->toolTip(), this, [this] { emit inputToggled(channel_); })->setEnabled(input_->isEnabled());
    menu.addAction(folder_->icon(), folder_->toolTip(), this, [this] { emit openFolderRequested(channel_); });
    menu.addAction(edit_->icon(), edit_->toolTip(), this, [this] { emit editRequested(channel_); })->setEnabled(edit_->isEnabled());
    menu.addAction(remove_->icon(), remove_->toolTip(), this, [this] { emit removeRequested(channel_); })->setEnabled(remove_->isEnabled());
    menu.exec(e->globalPos());
}

void ChannelTile::mouseDoubleClickEvent(QMouseEvent*) {
    if (!channel_->isRecording()) emit editRequested(channel_);
}

void ChannelTile::setBoolProperty(QWidget* w, const char* name, bool value) {
    if (w->property(name).toBool() == value) return;
    w->QObject::setProperty(name, value);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

void ChannelTile::setPill(const QString& text, const QColor& color) {
    if (text == pillText_) return;
    pillText_ = text;
    pill_->setText(text);
    pill_->setStyleSheet(QStringLiteral("background:%1;").arg(color.name()));
}

void ChannelTile::refreshPreview() {
    preview_->setImage(channel_->preview());
    std::array<float, 16> peaks{};
    const int n = channel_->takePeakLevels(peaks);
    meter_->setLevels(peaks, n);
}

void ChannelTile::refreshStatus() {
    const ChannelConfig cfg = channel_->config();
    const ChannelStatus st = channel_->status();
    const bool inputOn = channel_->inputRunning();

    name_->setText(QString::fromStdString(cfg.name));
    summary_->setText(configSummary(cfg));

    // Preview overlay and state badge.
    PreviewWidget::Overlay ov;
    ov.recording = st.recording;
    const bool stale = st.inputState == SourceState::Running && st.msSinceLastFrame > 2000;
    if (!inputOn) {
        ov.message = tr("INPUT OFF");
        ov.detail = input_->isVisibleTo(this) ? tr("Press the power button to start the input")
                                              : tr("Right-click to start the input");
    } else {
        switch (st.inputState) {
        case SourceState::Stopped:
        case SourceState::Starting:
            ov.message = tr("CONNECTING…");
            ov.detail = QString::fromStdString(st.inputMessage);
            break;
        case SourceState::Reconnecting:
            ov.message = tr("RECONNECTING");
            ov.messageColor = theme::kWarn;
            ov.detail = QString::fromStdString(st.inputMessage);
            break;
        case SourceState::NoSignal:
            ov.message = tr("NO SIGNAL");
            ov.messageColor = theme::kWarn;
            break;
        case SourceState::Error:
            ov.message = tr("INPUT ERROR");
            ov.messageColor = theme::kRecord;
            ov.detail = QString::fromStdString(st.inputMessage);
            break;
        case SourceState::Running:
            if (stale) {
                ov.message = tr("NO VIDEO");
                ov.messageColor = theme::kWarn;
            }
            break;
        }
        if (st.inputState == SourceState::Running || st.inputState == SourceState::NoSignal) {
            ov.timecode = QString::fromStdString(st.timecode);
            ov.format = QString::fromStdString(st.videoFormat.shortName());
        }
    }
    preview_->setOverlay(ov);

    const bool failed = st.hasRecording && st.recorder.state == RecorderState::Failed && !st.recording;
    if (st.recording) setPill(tr("REC"), theme::kRecord);
    else if (st.finalizing) setPill(tr("FINALIZING"), theme::kAccent);
    else if (!inputOn) setPill(tr("OFF"), theme::kMuted);
    else if (st.inputState == SourceState::Running && !stale) setPill(tr("LIVE"), theme::kOk);
    else if (st.inputState == SourceState::Error) setPill(tr("ERROR"), theme::kRecord);
    else if (st.inputState == SourceState::NoSignal || stale || st.inputState == SourceState::Reconnecting)
        setPill(tr("NO SIGNAL"), theme::kWarn);
    else setPill(tr("STARTING"), theme::kMuted);

    // Timer and recording info.
    setBoolProperty(this, "recording", st.recording);
    setBoolProperty(this, "failed", failed);
    setBoolProperty(elapsed_, "recording", st.recording);
    setBoolProperty(elapsedSmall_, "recording", st.recording);
    if (st.recording || st.finalizing) elapsed_->setText(formatElapsed(st.recorder.durationSec));
    else if (!st.hasRecording) elapsed_->setText(QStringLiteral("00:00:00"));
    elapsedSmall_->setText(elapsed_->text());

    if (st.hasRecording && !st.recorder.currentFile.empty()) {
        const QString file = QString::fromStdString(st.recorder.currentFile).section(QRegularExpression(QStringLiteral("[\\\\/]")), -1);
        QString text = QStringLiteral("%1 · %2").arg(file, formatBytes(st.recorder.bytesWritten));
        if (st.recording && st.recorder.averageBitrateKbps > 0)
            text += QStringLiteral(" · %1 Mb/s").arg(st.recorder.averageBitrateKbps / 1000.0, 0, 'f', 1);
        if (st.finalizing) text += tr(" · finalizing…");
        info_->setText(info_->fontMetrics().elidedText(text, Qt::ElideMiddle, std::max(60, info_->width())));
        info_->setToolTip(QString::fromStdString(st.recorder.currentFile));
        infoSmall_->setText(text + QStringLiteral(" · ") + summary_->text());
    } else {
        const QString dir = QString::fromStdString(cfg.output.directory);
        info_->setText(info_->fontMetrics().elidedText(dir, Qt::ElideMiddle, std::max(60, info_->width())));
        info_->setToolTip(dir);
        infoSmall_->setText(dir + QStringLiteral(" · ") + summary_->text());
    }
    infoSmall_->setToolTip(info_->toolTip());

    QString warning;
    if (failed) {
        warning = QString::fromStdString(st.recorder.error);
    } else {
        if (st.hasRecording && st.recorder.framesDropped > 0) warning = tr("%1 dropped").arg(st.recorder.framesDropped);
        if (st.hasRecording && st.recorder.framesDuplicated > 0)
            warning += (warning.isEmpty() ? QString() : QStringLiteral(" · ")) + tr("%1 repeated").arg(st.recorder.framesDuplicated);
    }
    // With the file row folded away, problems lead the one-line file info, or
    // replace the source name when there is no room for that either.
    const QString warningCss = QStringLiteral("color:%1;").arg((failed ? theme::kRecord : theme::kWarn).name());
    const bool warnInLine = infoSmall_->isVisibleTo(this) && !warning.isEmpty();
    const bool warnInHeader = !infoRow_->isVisibleTo(this) && !warnInLine && !warning.isEmpty();
    if (warnInLine) {
        infoSmall_->setText(failed ? warning : warning + QStringLiteral(" · ") + infoSmall_->text());
        infoSmall_->setToolTip(warning);
    }
    setCss(infoSmall_, warnInLine ? warningCss : QString());
    source_->setText(warnInHeader ? warning : sourceSummary(cfg));
    source_->setToolTip(warnInHeader ? warning : QString());
    source_->setVisible(warnInHeader || header_->width() >= 150);  // narrow tiles: the name comes first
    setCss(source_, warnInHeader ? warningCss : QString());
    warning_->setText(warning);
    setCss(warning_, warningCss);
    warning_->setToolTip(failed ? warning : tr("Dropped: encoder could not keep up.\nRepeated: filled gaps in the input signal."));

    // Controls.
    rec_->setText(st.recording ? tr("STOP") : tr("REC"));
    rec_->setGlyph(st.recording ? VtrKey::Glyph::Stop : VtrKey::Glyph::Record);
    rec_->setToolTip(st.recording ? tr("Stop recording this channel") : tr("Record this channel"));
    rec_->setEnabled(st.recording || (inputOn && !st.finalizing && st.inputState != SourceState::Error));
    input_->setEnabled(!st.recording && !st.finalizing);
    input_->setToolTip(inputOn ? tr("Stop input") : tr("Start input"));
    edit_->setEnabled(!st.recording && !st.finalizing);
    remove_->setEnabled(!st.recording && !st.finalizing);
}
