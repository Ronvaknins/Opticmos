#include "ChannelDialog.h"

#include "ConfigStore.h"

#include "core/FileNaming.h"
#include "core/FormatCatalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace opticmos;

namespace {

void setItemEnabled(QComboBox* combo, int index, bool enabled) {
    if (auto* model = qobject_cast<QStandardItemModel*>(combo->model()))
        if (QStandardItem* item = model->item(index)) item->setEnabled(enabled);
}

bool itemEnabled(QComboBox* combo, int index) {
    if (auto* model = qobject_cast<QStandardItemModel*>(combo->model()))
        if (QStandardItem* item = model->item(index)) return item->isEnabled();
    return true;
}

void selectData(QComboBox* combo, const QVariant& value) {
    const int i = combo->findData(value);
    if (i >= 0) combo->setCurrentIndex(i);
}

// Moves the selection to the first enabled item if the current one is disabled.
void ensureEnabledSelection(QComboBox* combo) {
    if (combo->currentIndex() >= 0 && itemEnabled(combo, combo->currentIndex())) return;
    for (int i = 0; i < combo->count(); ++i)
        if (itemEnabled(combo, i)) {
            combo->setCurrentIndex(i);
            return;
        }
}

QLabel* hint(const QString& text, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("Hint"));
    l->setWordWrap(true);
    return l;
}

QFormLayout* makeForm(QWidget* page) {
    auto* form = new QFormLayout(page);
    form->setContentsMargins(16, 16, 16, 16);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(9);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return form;
}

QString rateKey(Rational r) { return QStringLiteral("%1/%2").arg(r.num).arg(r.den); }

} // namespace

ChannelDialog::ChannelDialog(const ChannelConfig& config, bool isNew, QWidget* parent) : QDialog(parent), base_(config) {
    setWindowTitle(isNew ? tr("Add channel") : tr("Channel settings - %1").arg(QString::fromStdString(config.name)));
    setMinimumWidth(560);

    auto* root = new QVBoxLayout(this);
    auto* top = new QFormLayout;
    top->setHorizontalSpacing(14);
    name_ = new QLineEdit(this);
    autoStart_ = new QCheckBox(tr("Start input when Opticmos starts"), this);
    top->addRow(tr("Name"), name_);
    top->addRow(QString(), autoStart_);
    root->addLayout(top);

    auto* tabs = new QTabWidget(this);
    tabs->addTab(buildInputTab(), tr("Input"));
    tabs->addTab(buildVideoTab(), tr("Video"));
    tabs->addTab(buildAudioTab(), tr("Audio"));
    tabs->addTab(buildOutputTab(), tr("Output"));
    root->addWidget(tabs, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(isNew ? tr("Add channel") : tr("Save"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ChannelDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &ChannelDialog::reject);
    root->addWidget(buttons);

    load(config);
    connect(name_, &QLineEdit::textChanged, this, &ChannelDialog::updateFilenamePreview);
}

// ---------------------------------------------------------------------------

QWidget* ChannelDialog::buildInputTab() {
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);

    auto* typeRow = new QWidget(page);
    auto* typeForm = makeForm(typeRow);
    typeForm->setContentsMargins(16, 16, 16, 0);
    sourceType_ = new QComboBox(typeRow);
    sourceType_->addItem(tr("Blackmagic DeckLink (SDI / HDMI)"), static_cast<int>(SourceType::DeckLink));
    sourceType_->addItem(tr("Network stream (SRT, RTSP, RTMP, UDP, HLS)"), static_cast<int>(SourceType::Stream));
    sourceType_->addItem(tr("Test pattern (bars, tone, burnt-in timecode)"), static_cast<int>(SourceType::TestPattern));
    typeForm->addRow(tr("Input type"), sourceType_);
    v->addWidget(typeRow);

    sourcePages_ = new QStackedWidget(page);
    v->addWidget(sourcePages_, 1);

    // DeckLink
    auto* dl = new QWidget;
    auto* dlForm = makeForm(dl);
    dlDevice_ = new QComboBox(dl);
    dlMode_ = new QComboBox(dl);
    dlTenBit_ = new QCheckBox(tr("Capture 10-bit (v210)"), dl);
    dlAudio_ = new QComboBox(dl);
    for (int n : {2, 8, 16}) dlAudio_->addItem(tr("%1 channels").arg(n), n);
    dlStatus_ = hint(QString(), dl);
    dlForm->addRow(tr("Device"), dlDevice_);
    dlForm->addRow(tr("Video mode"), dlMode_);
    dlForm->addRow(QString(), dlTenBit_);
    dlForm->addRow(tr("Embedded audio"), dlAudio_);
    dlForm->addRow(QString(), dlStatus_);
    sourcePages_->addWidget(dl);

    devices_ = enumerateDeckLinkDevices();
    if (devices_.empty()) {
        dlDevice_->addItem(tr("No DeckLink devices found"), -1);
        dlDevice_->setEnabled(false);
        const std::string status = deckLinkDriverStatus();
        dlStatus_->setText(status.empty() ? tr("The Desktop Video driver is installed but no capture device was found.")
                                          : QString::fromStdString(status) +
                                                tr(". Install Blackmagic Desktop Video to use DeckLink cards."));
    } else {
        for (const auto& d : devices_)
            dlDevice_->addItem(QStringLiteral("%1: %2").arg(d.index + 1).arg(QString::fromStdString(d.displayName)), d.index);
    }
    connect(dlDevice_, &QComboBox::currentIndexChanged, this, &ChannelDialog::onDeckLinkDeviceChanged);

    // Stream
    auto* st = new QWidget;
    auto* stForm = makeForm(st);
    url_ = new QLineEdit(st);
    url_->setPlaceholderText(QStringLiteral("srt://192.168.1.20:9000?mode=caller&latency=200000"));
    rtspTransport_ = new QComboBox(st);
    rtspTransport_->addItem(QStringLiteral("TCP"), QStringLiteral("tcp"));
    rtspTransport_->addItem(QStringLiteral("UDP"), QStringLiteral("udp"));
    hwDecode_ = new QCheckBox(tr("Decode on the GPU (D3D11VA) when possible"), st);
    timeout_ = new QSpinBox(st);
    timeout_->setRange(1, 120);
    timeout_->setSuffix(tr(" s"));
    reconnect_ = new QSpinBox(st);
    reconnect_->setRange(1, 60);
    reconnect_->setSuffix(tr(" s"));
    stForm->addRow(tr("URL"), url_);
    stForm->addRow(QString(), hint(tr("Examples: srt://host:port?mode=caller · srt://:9000?mode=listener · "
                                      "rtsp://user:pass@camera/stream · rtmp://server/app/key · udp://@239.1.1.1:5000"),
                                   st));
    stForm->addRow(tr("RTSP transport"), rtspTransport_);
    stForm->addRow(QString(), hwDecode_);
    stForm->addRow(tr("No-data timeout"), timeout_);
    stForm->addRow(tr("Reconnect delay"), reconnect_);
    sourcePages_->addWidget(st);

    // Test pattern
    auto* tp = new QWidget;
    auto* tpForm = makeForm(tp);
    tpSize_ = new QComboBox(tp);
    for (auto [w, h] : {std::pair{3840, 2160}, {1920, 1080}, {1280, 720}, {720, 576}, {720, 486}})
        tpSize_->addItem(QStringLiteral("%1 x %2").arg(w).arg(h), QSize(w, h));
    tpRate_ = new QComboBox(tp);
    const std::pair<const char*, Rational> rates[] = {{"23.976", {24000, 1001}}, {"24", {24, 1}}, {"25", {25, 1}},
                                                      {"29.97", {30000, 1001}}, {"30", {30, 1}}, {"50", {50, 1}},
                                                      {"59.94", {60000, 1001}}, {"60", {60, 1}}};
    for (const auto& [label, r] : rates) tpRate_->addItem(QString::fromLatin1(label), rateKey(r));
    tpInterlaced_ = new QCheckBox(tr("Interlaced (top field first)"), tp);
    tpAudio_ = new QSpinBox(tp);
    tpAudio_->setRange(1, 16);
    tpForm->addRow(tr("Resolution"), tpSize_);
    tpForm->addRow(tr("Frame rate"), tpRate_);
    tpForm->addRow(QString(), tpInterlaced_);
    tpForm->addRow(tr("Audio channels"), tpAudio_);
    sourcePages_->addWidget(tp);

    connect(sourceType_, &QComboBox::currentIndexChanged, this, &ChannelDialog::onSourceTypeChanged);
    return page;
}

QWidget* ChannelDialog::buildVideoTab() {
    auto* page = new QWidget;
    videoForm_ = makeForm(page);

    encoder_ = new QComboBox(page);
    for (const auto& v : FormatCatalog::videoCodecs()) {
        const Availability av = FormatCatalog::availability(v.encoder);
        QString label = QString::fromStdString(v.label);
        if (av == Availability::NoDevice || av == Availability::NotCompiled) label += tr("  (not available)");
        encoder_->addItem(label, QString::fromStdString(v.encoder));
        setItemEnabled(encoder_, encoder_->count() - 1, av != Availability::NoDevice && av != Availability::NotCompiled);
    }
    profile_ = new QComboBox(page);
    rateControl_ = new QComboBox(page);
    rateControl_->addItem(tr("Variable bitrate (VBR)"), static_cast<int>(RateControl::VBR));
    rateControl_->addItem(tr("Constant bitrate (CBR)"), static_cast<int>(RateControl::CBR));
    rateControl_->addItem(tr("Constant quality"), static_cast<int>(RateControl::ConstantQuality));
    bitrate_ = new QDoubleSpinBox(page);
    bitrate_->setRange(0.5, 800.0);
    bitrate_->setDecimals(1);
    bitrate_->setSuffix(tr(" Mb/s"));
    maxBitrate_ = new QDoubleSpinBox(page);
    maxBitrate_->setRange(0.0, 1200.0);
    maxBitrate_->setDecimals(1);
    maxBitrate_->setSuffix(tr(" Mb/s"));
    maxBitrate_->setSpecialValueText(tr("Automatic (1.5x)"));
    quality_ = new QSpinBox(page);
    quality_->setRange(0, 51);
    quality_->setToolTip(tr("Lower is better quality. NVENC CQ / x264 CRF / QSV ICQ / AMF QP."));
    preset_ = new QComboBox(page);
    gop_ = new QDoubleSpinBox(page);
    gop_->setRange(0.04, 10.0);
    gop_->setDecimals(2);
    gop_->setSingleStep(0.5);
    gop_->setSuffix(tr(" s"));
    tenBit_ = new QCheckBox(tr("10-bit encoding"), page);
    encoderNote_ = hint(QString(), page);

    videoForm_->addRow(tr("Encoder"), encoder_);
    videoForm_->addRow(tr("Profile"), profile_);
    videoForm_->addRow(tr("Rate control"), rateControl_);
    videoForm_->addRow(tr("Bitrate"), bitrate_);
    videoForm_->addRow(tr("Maximum bitrate"), maxBitrate_);
    videoForm_->addRow(tr("Quality"), quality_);
    videoForm_->addRow(tr("Preset"), preset_);
    videoForm_->addRow(tr("Keyframe interval"), gop_);
    videoForm_->addRow(QString(), tenBit_);
    videoForm_->addRow(QString(), encoderNote_);

    connect(encoder_, &QComboBox::currentIndexChanged, this, &ChannelDialog::onEncoderChanged);
    connect(rateControl_, &QComboBox::currentIndexChanged, this, &ChannelDialog::updateVideoRows);
    return page;
}

QWidget* ChannelDialog::buildAudioTab() {
    auto* page = new QWidget;
    audioForm_ = makeForm(page);
    audioEnabled_ = new QCheckBox(tr("Record audio"), page);
    audioCodec_ = new QComboBox(page);
    for (const auto& a : FormatCatalog::audioCodecs())
        audioCodec_->addItem(QString::fromStdString(a.label), QString::fromStdString(a.encoder));
    audioChannels_ = new QComboBox(page);
    for (int n : {1, 2, 4, 8, 16}) audioChannels_->addItem(n == 1 ? tr("1 channel") : tr("%1 channels").arg(n), n);
    audioLayout_ = new QComboBox(page);
    audioLayout_->addItem(tr("One multichannel track"), static_cast<int>(AudioTrackLayout::Multichannel));
    audioLayout_->addItem(tr("Stereo pairs (one track per pair)"), static_cast<int>(AudioTrackLayout::StereoPairs));
    audioLayout_->addItem(tr("Mono tracks (one track per channel)"), static_cast<int>(AudioTrackLayout::Mono));
    audioBitrate_ = new QSpinBox(page);
    audioBitrate_->setRange(64, 512);
    audioBitrate_->setSingleStep(32);
    audioBitrate_->setSuffix(tr(" kb/s per track"));

    audioForm_->addRow(QString(), audioEnabled_);
    audioForm_->addRow(tr("Codec"), audioCodec_);
    audioForm_->addRow(tr("Channels"), audioChannels_);
    audioForm_->addRow(tr("Track layout"), audioLayout_);
    audioForm_->addRow(tr("Bitrate"), audioBitrate_);
    audioForm_->addRow(QString(), hint(tr("Channels are taken from the input in order (1-2, 3-4, ...). "
                                          "AAC tracks carry at most two channels. Broadcast MXF usually uses mono tracks."),
                                       page));
    connect(audioEnabled_, &QCheckBox::toggled, this, &ChannelDialog::updateAudioRows);
    connect(audioCodec_, &QComboBox::currentIndexChanged, this, &ChannelDialog::updateAudioRows);
    return page;
}

QWidget* ChannelDialog::buildOutputTab() {
    auto* page = new QWidget;
    auto* form = makeForm(page);
    container_ = new QComboBox(page);
    for (const auto& c : FormatCatalog::containers())
        container_->addItem(QString::fromStdString(c.label), QString::fromStdString(c.key));

    folder_ = new QLineEdit(page);
    auto* browse = new QPushButton(tr("Browse…"), page);
    auto* folderRow = new QHBoxLayout;
    folderRow->addWidget(folder_, 1);
    folderRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Recording folder"), folder_->text());
        if (!dir.isEmpty()) folder_->setText(QDir::toNativeSeparators(dir));
    });

    template_ = new QLineEdit(page);
    filenamePreview_ = hint(QString(), page);
    segment_ = new QSpinBox(page);
    segment_->setRange(0, 24 * 60);
    segment_->setSuffix(tr(" min"));
    segment_->setSpecialValueText(tr("Off - one file per recording"));
    fragmented_ = new QCheckBox(tr("Crash-safe fragmented file (readable while growing and after power loss)"), page);
    timecode_ = new QComboBox(page);
    timecode_->addItem(tr("From input (RP188 / VITC), else time of day"), static_cast<int>(TimecodeSource::Embedded));
    timecode_->addItem(tr("Time of day"), static_cast<int>(TimecodeSource::TimeOfDay));
    timecode_->addItem(tr("Start at 00:00:00:00"), static_cast<int>(TimecodeSource::Zero));

    form->addRow(tr("Container"), container_);
    form->addRow(tr("Folder"), folderRow);
    form->addRow(tr("File name"), template_);
    form->addRow(QString(), filenamePreview_);
    form->addRow(QString(), hint(tr("Tokens: {channel} {date} {time} {yyyy} {MM} {dd} {HH} {mm} {ss} {seg}"), page));
    form->addRow(tr("Split every"), segment_);
    form->addRow(QString(), fragmented_);
    form->addRow(tr("Timecode"), timecode_);

    connect(container_, &QComboBox::currentIndexChanged, this, &ChannelDialog::onContainerChanged);
    connect(template_, &QLineEdit::textChanged, this, &ChannelDialog::updateFilenamePreview);
    return page;
}

// ---------------------------------------------------------------------------

void ChannelDialog::load(const ChannelConfig& c) {
    name_->setText(QString::fromStdString(c.name));
    autoStart_->setChecked(c.autoStartInput);

    const SourceConfig& s = c.source;
    selectData(sourceType_, static_cast<int>(s.type));
    if (!devices_.empty()) {
        int idx = s.deckLinkIndex;
        for (const auto& d : devices_)
            if (s.deckLinkPersistentId != 0 && d.persistentId == s.deckLinkPersistentId) idx = d.index;
        selectData(dlDevice_, idx);
    }
    onDeckLinkDeviceChanged();
    selectData(dlMode_, QString::fromStdString(s.deckLinkMode));
    dlTenBit_->setChecked(s.tenBit);
    selectData(dlAudio_, s.audioChannels <= 2 ? 2 : s.audioChannels <= 8 ? 8 : 16);
    url_->setText(QString::fromStdString(s.url));
    selectData(rtspTransport_, QString::fromStdString(s.rtspTransport));
    hwDecode_->setChecked(s.hardwareDecode);
    timeout_->setValue(s.timeoutMs / 1000);
    reconnect_->setValue(s.reconnectDelayMs / 1000);
    selectData(tpSize_, QSize(s.width, s.height));
    selectData(tpRate_, rateKey(s.frameRate));
    tpInterlaced_->setChecked(s.interlaced);
    tpAudio_->setValue(s.audioChannels);
    onSourceTypeChanged();

    const VideoEncoderConfig& v = c.video;
    selectData(encoder_, QString::fromStdString(v.encoder));
    ensureEnabledSelection(encoder_);
    onEncoderChanged();
    if (!v.profile.empty()) selectData(profile_, QString::fromStdString(v.profile));
    if (!v.preset.empty()) selectData(preset_, QString::fromStdString(v.preset));
    selectData(rateControl_, static_cast<int>(v.rateControl));
    bitrate_->setValue(v.bitrateKbps / 1000.0);
    maxBitrate_->setValue(v.maxBitrateKbps / 1000.0);
    quality_->setValue(v.quality);
    gop_->setValue(v.gopSeconds);
    tenBit_->setChecked(v.tenBit);

    const AudioEncoderConfig& a = c.audio;
    audioEnabled_->setChecked(a.enabled);
    selectData(audioCodec_, QString::fromStdString(a.encoder));
    selectData(audioChannels_, a.channels);
    selectData(audioLayout_, static_cast<int>(a.layout));
    audioBitrate_->setValue(a.bitrateKbps);

    const OutputConfig& o = c.output;
    selectData(container_, QString::fromStdString(o.container));
    folder_->setText(QString::fromStdString(o.directory));
    template_->setText(QString::fromStdString(o.filenameTemplate));
    segment_->setValue(o.segmentMinutes);
    fragmented_->setChecked(o.fragmented);
    selectData(timecode_, static_cast<int>(o.timecode));

    onContainerChanged();
    updateVideoRows();
    updateFilenamePreview();
}

ChannelConfig ChannelDialog::config() const {
    ChannelConfig c = base_;
    c.name = name_->text().trimmed().toStdString();
    c.autoStartInput = autoStart_->isChecked();

    SourceConfig& s = c.source;
    s.type = static_cast<SourceType>(sourceType_->currentData().toInt());
    const int dlIndex = dlDevice_->currentData().toInt();
    if (dlIndex >= 0 && dlIndex < static_cast<int>(devices_.size())) {
        s.deckLinkIndex = dlIndex;
        s.deckLinkPersistentId = devices_[dlIndex].persistentId;
    }
    s.deckLinkMode = dlMode_->currentData().toString().toStdString();
    if (s.deckLinkMode.empty()) s.deckLinkMode = "auto";
    s.tenBit = dlTenBit_->isChecked();
    s.url = url_->text().trimmed().toStdString();
    s.rtspTransport = rtspTransport_->currentData().toString().toStdString();
    s.hardwareDecode = hwDecode_->isChecked();
    s.timeoutMs = timeout_->value() * 1000;
    s.reconnectDelayMs = reconnect_->value() * 1000;
    const QSize size = tpSize_->currentData().toSize();
    s.width = size.width();
    s.height = size.height();
    const QStringList rate = tpRate_->currentData().toString().split(QLatin1Char('/'));
    s.frameRate = Rational{rate.value(0).toInt(), rate.value(1).toInt()};
    s.interlaced = tpInterlaced_->isChecked();

    VideoEncoderConfig& v = c.video;
    v.encoder = encoder_->currentData().toString().toStdString();
    v.profile = profile_->currentData().toString().toStdString();
    v.preset = preset_->currentData().toString().toStdString();
    v.rateControl = static_cast<RateControl>(rateControl_->currentData().toInt());
    v.bitrateKbps = static_cast<int>(bitrate_->value() * 1000);
    v.maxBitrateKbps = static_cast<int>(maxBitrate_->value() * 1000);
    v.quality = quality_->value();
    v.gopSeconds = gop_->value();
    v.tenBit = tenBit_->isChecked() && tenBit_->isEnabled();

    AudioEncoderConfig& a = c.audio;
    a.enabled = audioEnabled_->isChecked();
    a.encoder = audioCodec_->currentData().toString().toStdString();
    a.channels = audioChannels_->currentData().toInt();
    a.layout = static_cast<AudioTrackLayout>(audioLayout_->currentData().toInt());
    a.bitrateKbps = audioBitrate_->value();

    // The input must deliver at least as many channels as are recorded.
    if (s.type == SourceType::DeckLink) {
        const int wanted = std::max(dlAudio_->currentData().toInt(), a.enabled ? a.channels : 2);
        s.audioChannels = wanted <= 2 ? 2 : wanted <= 8 ? 8 : 16;
    } else if (s.type == SourceType::TestPattern) {
        s.audioChannels = std::max(tpAudio_->value(), a.enabled ? a.channels : 1);
    }

    OutputConfig& o = c.output;
    o.container = container_->currentData().toString().toStdString();
    o.directory = QDir::toNativeSeparators(folder_->text().trimmed()).toStdString();
    o.filenameTemplate = template_->text().trimmed().toStdString();
    o.segmentMinutes = segment_->value();
    o.fragmented = fragmented_->isChecked();
    o.timecode = static_cast<TimecodeSource>(timecode_->currentData().toInt());
    return c;
}

void ChannelDialog::accept() {
    const ChannelConfig c = config();
    if (c.name.empty()) {
        QMessageBox::warning(this, windowTitle(), tr("Please enter a channel name."));
        return;
    }
    if (c.source.type == SourceType::DeckLink && devices_.empty()) {
        if (QMessageBox::question(this, windowTitle(),
                                  tr("No DeckLink device is available on this computer. Save the channel anyway?")) !=
            QMessageBox::Yes)
            return;
    }
    if (const std::string err = FormatCatalog::validate(c); !err.empty()) {
        QMessageBox::warning(this, windowTitle(), QString::fromStdString(err));
        return;
    }
    if (!QDir().mkpath(QString::fromStdString(c.output.directory))) {
        QMessageBox::warning(this, windowTitle(), tr("The folder %1 cannot be created.").arg(QString::fromStdString(c.output.directory)));
        return;
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------

void ChannelDialog::onSourceTypeChanged() {
    const auto type = static_cast<SourceType>(sourceType_->currentData().toInt());
    sourcePages_->setCurrentIndex(type == SourceType::DeckLink ? 0 : type == SourceType::Stream ? 1 : 2);
}

void ChannelDialog::onDeckLinkDeviceChanged() {
    const QString previous = dlMode_->currentData().toString();
    dlMode_->clear();
    dlMode_->addItem(tr("Auto-detect"), QStringLiteral("auto"));
    const int idx = dlDevice_->currentData().toInt();
    if (idx < 0 || idx >= static_cast<int>(devices_.size())) return;
    const DeckLinkDeviceInfo& d = devices_[idx];
    for (const auto& m : d.modes)
        dlMode_->addItem(QStringLiteral("%1  (%2)").arg(QString::fromStdString(m.name), QString::fromStdString(m.fourcc)),
                         QString::fromStdString(m.fourcc));
    if (!d.supportsFormatDetection)
        dlStatus_->setText(tr("%1 cannot detect the input format automatically: choose the video mode.")
                               .arg(QString::fromStdString(d.displayName)));
    else
        dlStatus_->setText(tr("%1 · %2 · up to %3 audio channels")
                               .arg(QString::fromStdString(d.modelName))
                               .arg(tr("auto-detect supported"))
                               .arg(d.maxAudioChannels));
    selectData(dlMode_, previous);
}

void ChannelDialog::onEncoderChanged() {
    const VideoCodecInfo* v = FormatCatalog::findVideo(encoder_->currentData().toString().toStdString());
    if (!v) return;
    profile_->clear();
    for (const auto& p : v->profiles) profile_->addItem(QString::fromStdString(p.label), QString::fromStdString(p.value));
    selectData(profile_, QString::fromStdString(v->defaultProfile));
    preset_->clear();
    for (const auto& p : v->presets) preset_->addItem(QString::fromStdString(p.label), QString::fromStdString(p.value));
    selectData(preset_, QString::fromStdString(v->defaultPreset));
    tenBit_->setEnabled(v->supportsTenBit && v->usesBitrate);

    QString note;
    switch (v->vendor) {
    case EncoderVendor::Nvidia: note = tr("Encoded on the NVIDIA GPU (NVENC). Consumer GeForce cards limit concurrent sessions."); break;
    case EncoderVendor::Intel: note = tr("Encoded on the Intel GPU (Quick Sync)."); break;
    case EncoderVendor::Amd: note = tr("Encoded on the AMD GPU (AMF)."); break;
    case EncoderVendor::Software:
        note = v->usesBitrate ? tr("Encoded on the CPU. Prefer a GPU encoder for many channels.")
                              : tr("Intra-frame editing codec encoded on the CPU; bitrate follows the profile.");
        if (v->codecId == AV_CODEC_ID_MPEG2VIDEO) note = tr("Sony XDCAM HD422: 50 Mb/s 4:2:2 long-GOP MPEG-2 for 1080i/p and 720p.");
        break;
    }
    const Availability av = FormatCatalog::availability(v->encoder);
    if (av == Availability::NoDevice || av == Availability::NotCompiled)
        note = QString::fromStdString(v->label + ": " + FormatCatalog::availabilityText(av));
    encoderNote_->setText(note);

    // Keep the container valid for this codec.
    if (container_) {
        for (int i = 0; i < container_->count(); ++i) {
            const ContainerInfo* c = FormatCatalog::findContainer(container_->itemData(i).toString().toStdString());
            setItemEnabled(container_, i, c && FormatCatalog::compatible(*c, *v));
        }
        ensureEnabledSelection(container_);
    }
    updateVideoRows();
}

void ChannelDialog::updateVideoRows() {
    const VideoCodecInfo* v = FormatCatalog::findVideo(encoder_->currentData().toString().toStdString());
    if (!v) return;
    const auto rc = static_cast<RateControl>(rateControl_->currentData().toInt());
    videoForm_->setRowVisible(profile_, !v->profiles.empty());
    videoForm_->setRowVisible(rateControl_, v->usesBitrate);
    videoForm_->setRowVisible(bitrate_, v->usesBitrate && rc != RateControl::ConstantQuality);
    videoForm_->setRowVisible(maxBitrate_, v->usesBitrate && rc == RateControl::VBR);
    videoForm_->setRowVisible(quality_, v->usesBitrate && v->supportsQuality && rc == RateControl::ConstantQuality);
    videoForm_->setRowVisible(preset_, !v->presets.empty());
    videoForm_->setRowVisible(gop_, v->usesBitrate);
    videoForm_->setRowVisible(tenBit_, v->usesBitrate);
}

void ChannelDialog::onContainerChanged() {
    const ContainerInfo* c = FormatCatalog::findContainer(container_->currentData().toString().toStdString());
    if (!c) return;
    for (int i = 0; i < audioCodec_->count(); ++i) {
        const AudioCodecInfo* a = FormatCatalog::findAudio(audioCodec_->itemData(i).toString().toStdString());
        setItemEnabled(audioCodec_, i, a && FormatCatalog::compatible(*c, *a));
    }
    ensureEnabledSelection(audioCodec_);
    fragmented_->setEnabled(c->supportsFragmented);
    updateAudioRows();
    updateFilenamePreview();
}

void ChannelDialog::updateAudioRows() {
    const bool on = audioEnabled_->isChecked();
    const AudioCodecInfo* a = FormatCatalog::findAudio(audioCodec_->currentData().toString().toStdString());
    audioForm_->setRowVisible(audioCodec_, on);
    audioForm_->setRowVisible(audioChannels_, on);
    audioForm_->setRowVisible(audioLayout_, on);
    audioForm_->setRowVisible(audioBitrate_, on && a && a->compressed);
}

void ChannelDialog::updateFilenamePreview() {
    const ContainerInfo* c = FormatCatalog::findContainer(container_->currentData().toString().toStdString());
    const std::string name = expandFilenameTemplate(template_->text().toStdString(), name_->text().toStdString(), 1,
                                                    std::chrono::system_clock::now());
    filenamePreview_->setText(tr("Example: %1%2").arg(QString::fromStdString(name), c ? QString::fromStdString(c->extension) : QString()));
}
