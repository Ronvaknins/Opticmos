#pragma once

#include "core/Channel.h"

#include <QFrame>

class AudioMeter;
class PreviewWidget;
class QLabel;
class QToolButton;
class VtrKey;

// One channel's card in the grid: live preview, meters, record timer, file
// and health information, and the channel's controls.
class ChannelTile : public QFrame {
    Q_OBJECT
public:
    ChannelTile(opticmos::Channel* channel, QWidget* parent = nullptr);

    opticmos::Channel* channel() const { return channel_; }

    // Smallest cell that still shows a useful video above its controls.
    static constexpr QSize kMinUsable{150, 90};

    // What accompanies the video. Controls always sit below it; shorter cells
    // fold them into fewer rows.
    enum class Detail {
        Full,        // title above; timer, file and buttons rows below
        Compact,     // title above; one row below with buttons, timer and file
        BottomLine,  // title, buttons, timer and file all on one row below
        TitleOnly,   // title above; actions remain in the context menu
    };
    struct Arrangement {
        Detail detail = Detail::TitleOnly;
        double score = 0.0;
    };
    // The arrangement that shows the most video in a cell of the given size,
    // folding rows only when that enlarges the video considerably.
    Arrangement bestArrangement(QSize cell, int meterWidth) const;
    void arrange(const QRect& cell, const Arrangement& arrangement);
    int meterWidth() const;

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
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    void setPill(const QString& text, const QColor& color);
    void setBoolProperty(QWidget* w, const char* name, bool value);
    void rebuildLayout(bool tight);

    opticmos::Channel* channel_;
    QWidget* header_;
    QWidget* timeRow_;
    QWidget* infoRow_;
    QWidget* buttons_;
    QLabel* name_;
    QLabel* source_;
    QLabel* pill_;
    PreviewWidget* preview_;
    AudioMeter* meter_;
    QLabel* elapsed_;
    QLabel* elapsedSmall_;  // timer and file info among the buttons, for when
    QLabel* infoSmall_;     // their own rows are folded away
    QLabel* summary_;
    QLabel* info_;
    QLabel* warning_;
    VtrKey* rec_;
    QToolButton* input_;
    QToolButton* folder_;
    QToolButton* edit_;
    QToolButton* remove_;
    QString pillText_;
    Arrangement arrangement_;
    bool tight_ = false;
};
