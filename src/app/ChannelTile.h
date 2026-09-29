#pragma once

#include "core/Channel.h"

#include <QFrame>

class AudioMeter;
class PreviewWidget;
class QLabel;
class QPushButton;
class QToolButton;

// One channel's card in the grid: live preview, meters, record timer, file
// and health information, and the channel's controls.
class ChannelTile : public QFrame {
    Q_OBJECT
public:
    ChannelTile(opticmos::Channel* channel, QWidget* parent = nullptr);

    opticmos::Channel* channel() const { return channel_; }

    // Narrowest tile that still fits the header and controls.
    static constexpr int kMinWidth = 380;
    // Horizontal space a tile needs besides the preview: margins, frame and an
    // allowance for the meters (fixed, so tiles in a row share one height).
    static constexpr int kSideChrome = 20 + 2 + 72;

    // Height of everything except the preview (header, timer, info, buttons).
    int chromeHeight() const;
    // Applied by the main window's grid layout.
    void setTileSize(int width, int previewHeight);

    void refreshPreview();  // display rate: preview image and meters
    void refreshStatus();   // a few times per second: text, badges, buttons

signals:
    void recordToggled(opticmos::Channel* channel);
    void inputToggled(opticmos::Channel* channel);
    void editRequested(opticmos::Channel* channel);
    void removeRequested(opticmos::Channel* channel);
    void openFolderRequested(opticmos::Channel* channel);

protected:
    void mouseDoubleClickEvent(QMouseEvent* e) override;

private:
    void setPill(const QString& text, const QColor& color);
    void setBoolProperty(QWidget* w, const char* name, bool value);

    opticmos::Channel* channel_;
    QLabel* name_;
    QLabel* source_;
    QLabel* pill_;
    PreviewWidget* preview_;
    AudioMeter* meter_;
    QLabel* elapsed_;
    QLabel* summary_;
    QLabel* info_;
    QLabel* warning_;
    QPushButton* rec_;
    QToolButton* input_;
    QToolButton* folder_;
    QToolButton* edit_;
    QToolButton* remove_;
    QString pillText_;
};
