#include "ChannelTile.h"

#include "AudioMeter.h"
#include "PreviewWidget.h"
#include "Theme.h"

#include "core/FormatCatalog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

using namespace opticmos;

namespace {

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
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(7);

    // Header
    auto* header = new QHBoxLayout;
    name_ = new QLabel(this);
    name_->setObjectName(QStringLiteral("TileName"));
    source_ = new QLabel(this);
    source_->setObjectName(QStringLiteral("TileSource"));
    pill_ = new QLabel(this);
    pill_->setObjectName(QStringLiteral("StatePill"));
    pill_->setAlignment(Qt::AlignCenter);
    header->addWidget(name_);
    header->addSpacing(8);
    header->addWidget(source_, 1);
    header->addWidget(pill_);
    root->addLayout(header);

    // Preview + meters
    auto* body = new QHBoxLayout;
    body->setSpacing(4);
    preview_ = new PreviewWidget(this);
    meter_ = new AudioMeter(this);
    body->addWidget(preview_, 1);
    body->addWidget(meter_);
    root->addLayout(body);
    preview_->setFixedHeight(270);  // replaced by setTileSize() from the grid
    meter_->setFixedHeight(270);

    // Timer + summary
    auto* timeRow = new QHBoxLayout;
    elapsed_ = new QLabel(QStringLiteral("00:00:00"), this);
    elapsed_->setObjectName(QStringLiteral("TileElapsed"));
    QFont mono(theme::monoFontFamily());
    mono.setPointSizeF(15);
    elapsed_->setFont(mono);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("TileInfo"));
    summary_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    timeRow->addWidget(elapsed_);
    timeRow->addStretch(1);
    timeRow->addWidget(summary_);
    root->addLayout(timeRow);

    auto* infoRow = new QHBoxLayout;
    info_ = new QLabel(this);
    info_->setObjectName(QStringLiteral("TileInfo"));
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info_->setMinimumWidth(50);
    warning_ = new QLabel(this);
    warning_->setObjectName(QStringLiteral("TileWarning"));
    warning_->setWordWrap(false);
    infoRow->addWidget(info_, 1);
    infoRow->addWidget(warning_);
    root->addLayout(infoRow);

    // Controls
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    rec_ = new QPushButton(this);
    rec_->setObjectName(QStringLiteral("RecButton"));
    rec_->setCursor(Qt::PointingHandCursor);
    rec_->setMinimumWidth(96);
    input_ = iconButton("power", tr("Start / stop input"), this);
    folder_ = iconButton("folder", tr("Open recordings folder"), this);
    edit_ = iconButton("settings", tr("Channel settings"), this);
    remove_ = iconButton("trash", tr("Remove channel"), this);
    buttons->addWidget(rec_);
    buttons->addStretch(1);
    buttons->addWidget(input_);
    buttons->addWidget(folder_);
    buttons->addWidget(edit_);
    buttons->addWidget(remove_);
    root->addLayout(buttons);

    connect(rec_, &QPushButton::clicked, this, [this] { emit recordToggled(channel_); });
    connect(input_, &QToolButton::clicked, this, [this] { emit inputToggled(channel_); });
    connect(folder_, &QToolButton::clicked, this, [this] { emit openFolderRequested(channel_); });
    connect(edit_, &QToolButton::clicked, this, [this] { emit editRequested(channel_); });
    connect(remove_, &QToolButton::clicked, this, [this] { emit removeRequested(channel_); });

    refreshStatus();
}

int ChannelTile::chromeHeight() const {
    ensurePolished();  // stylesheet fonts/paddings change the answer
    // The preview has a fixed height, so the layout's size hint is chrome + preview.
    return sizeHint().height() - preview_->maximumHeight();
}

void ChannelTile::setTileSize(int width, int previewHeight) {
    if (this->width() == width && preview_->maximumHeight() == previewHeight) return;
    setFixedWidth(width);
    preview_->setFixedHeight(previewHeight);
    meter_->setFixedHeight(previewHeight);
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
    source_->setText(sourceSummary(cfg));
    summary_->setText(configSummary(cfg));

    // Preview overlay and state badge.
    PreviewWidget::Overlay ov;
    ov.recording = st.recording;
    const bool stale = st.inputState == SourceState::Running && st.msSinceLastFrame > 2000;
    if (!inputOn) {
        ov.message = tr("INPUT OFF");
        ov.detail = tr("Press the power button to start the input");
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
    if (st.recording || st.finalizing) elapsed_->setText(formatElapsed(st.recorder.durationSec));
    else if (!st.hasRecording) elapsed_->setText(QStringLiteral("00:00:00"));

    if (st.hasRecording && !st.recorder.currentFile.empty()) {
        const QString file = QString::fromStdString(st.recorder.currentFile).section(QRegularExpression(QStringLiteral("[\\\\/]")), -1);
        QString text = QStringLiteral("%1 · %2").arg(file, formatBytes(st.recorder.bytesWritten));
        if (st.recording && st.recorder.averageBitrateKbps > 0)
            text += QStringLiteral(" · %1 Mb/s").arg(st.recorder.averageBitrateKbps / 1000.0, 0, 'f', 1);
        if (st.finalizing) text += tr(" · finalizing…");
        info_->setText(info_->fontMetrics().elidedText(text, Qt::ElideMiddle, std::max(60, info_->width())));
        info_->setToolTip(QString::fromStdString(st.recorder.currentFile));
    } else {
        const QString dir = QString::fromStdString(cfg.output.directory);
        info_->setText(info_->fontMetrics().elidedText(dir, Qt::ElideMiddle, std::max(60, info_->width())));
        info_->setToolTip(dir);
    }

    QString warning;
    if (failed) {
        warning = QString::fromStdString(st.recorder.error);
        warning_->setStyleSheet(QStringLiteral("color:%1;").arg(theme::kRecord.name()));
    } else {
        warning_->setStyleSheet(QString());
        if (st.hasRecording && st.recorder.framesDropped > 0) warning = tr("%1 dropped").arg(st.recorder.framesDropped);
        if (st.hasRecording && st.recorder.framesDuplicated > 0)
            warning += (warning.isEmpty() ? QString() : QStringLiteral(" · ")) + tr("%1 repeated").arg(st.recorder.framesDuplicated);
    }
    warning_->setText(warning);
    warning_->setToolTip(failed ? warning : tr("Dropped: encoder could not keep up.\nRepeated: filled gaps in the input signal."));

    // Controls.
    rec_->setText(st.recording ? tr("STOP") : tr("REC"));
    rec_->setIcon(QIcon(st.recording ? QStringLiteral(":/icons/stop.svg") : QStringLiteral(":/icons/record.svg")));
    setBoolProperty(rec_, "recording", st.recording);
    rec_->setEnabled(st.recording || (inputOn && !st.finalizing && st.inputState != SourceState::Error));
    input_->setEnabled(!st.recording && !st.finalizing);
    input_->setToolTip(inputOn ? tr("Stop input") : tr("Start input"));
    edit_->setEnabled(!st.recording && !st.finalizing);
    remove_->setEnabled(!st.recording && !st.finalizing);
}
