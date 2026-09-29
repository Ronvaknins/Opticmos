#pragma once

#include "core/Config.h"
#include "core/sources/DeckLinkDevices.h"

#include <QDialog>

#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QSpinBox;
class QStackedWidget;
class QTabWidget;

// Add / edit a channel: input, video encoder, audio and output settings.
// Only valid codec/container/audio combinations can be selected.
class ChannelDialog : public QDialog {
    Q_OBJECT
public:
    ChannelDialog(const opticmos::ChannelConfig& config, bool isNew, QWidget* parent = nullptr);

    opticmos::ChannelConfig config() const;

protected:
    void accept() override;

private:
    QWidget* buildInputTab();
    QWidget* buildVideoTab();
    QWidget* buildAudioTab();
    QWidget* buildOutputTab();
    void load(const opticmos::ChannelConfig& c);

    void onSourceTypeChanged();
    void onDeckLinkDeviceChanged();
    void onEncoderChanged();
    void updateVideoRows();
    void onContainerChanged();
    void updateAudioRows();
    void updateFilenamePreview();

    opticmos::ChannelConfig base_;
    std::vector<opticmos::DeckLinkDeviceInfo> devices_;

    QLineEdit* name_ = nullptr;
    QCheckBox* autoStart_ = nullptr;

    QComboBox* sourceType_ = nullptr;
    QStackedWidget* sourcePages_ = nullptr;
    QComboBox* dlDevice_ = nullptr;
    QComboBox* dlMode_ = nullptr;
    QCheckBox* dlTenBit_ = nullptr;
    QComboBox* dlAudio_ = nullptr;
    QLabel* dlStatus_ = nullptr;
    QLineEdit* url_ = nullptr;
    QComboBox* rtspTransport_ = nullptr;
    QCheckBox* hwDecode_ = nullptr;
    QSpinBox* timeout_ = nullptr;
    QSpinBox* reconnect_ = nullptr;
    QComboBox* tpSize_ = nullptr;
    QComboBox* tpRate_ = nullptr;
    QCheckBox* tpInterlaced_ = nullptr;
    QSpinBox* tpAudio_ = nullptr;

    QFormLayout* videoForm_ = nullptr;
    QComboBox* encoder_ = nullptr;
    QComboBox* profile_ = nullptr;
    QComboBox* rateControl_ = nullptr;
    QDoubleSpinBox* bitrate_ = nullptr;
    QDoubleSpinBox* maxBitrate_ = nullptr;
    QSpinBox* quality_ = nullptr;
    QComboBox* preset_ = nullptr;
    QDoubleSpinBox* gop_ = nullptr;
    QCheckBox* tenBit_ = nullptr;
    QLabel* encoderNote_ = nullptr;

    QFormLayout* audioForm_ = nullptr;
    QCheckBox* audioEnabled_ = nullptr;
    QComboBox* audioCodec_ = nullptr;
    QComboBox* audioChannels_ = nullptr;
    QComboBox* audioLayout_ = nullptr;
    QSpinBox* audioBitrate_ = nullptr;

    QComboBox* container_ = nullptr;
    QLineEdit* folder_ = nullptr;
    QLineEdit* template_ = nullptr;
    QLabel* filenamePreview_ = nullptr;
    QSpinBox* segment_ = nullptr;
    QCheckBox* fragmented_ = nullptr;
    QComboBox* timecode_ = nullptr;
};
