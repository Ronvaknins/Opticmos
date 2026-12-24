#pragma once

#include "core/Engine.h"

#include <QMainWindow>

#include <vector>

class ChannelTile;
class QAction;
class QComboBox;
class QDockWidget;
class QGridLayout;
class QLabel;
class QScrollArea;
class TransportBar;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(opticmos::Engine& engine, QWidget* parent = nullptr);

    // Starts recording each channel as soon as its input delivers video
    // (gives up on a channel after 30 s).
    void recordWhenLive();

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void buildToolbar();
    void buildTransport();
    void buildMenus();
    void buildStatusBar();

    // How the channel grid is sized: every tile gets the same width and
    // preview-area height; the video is fitted 16:9 inside that area.
    struct GridFit {
        int columns = 1;
        int previewHeight = 0;
        int tileWidth = 0;
    };

    ChannelTile* createTile(opticmos::Channel* channel);
    GridFit computeFit() const;
    void relayout();
    void scheduleRelayout();

    void addChannel();
    void editChannel(opticmos::Channel* channel);
    void removeChannel(opticmos::Channel* channel);
    void toggleRecord(opticmos::Channel* channel);
    void toggleInput(opticmos::Channel* channel);
    void openFolder(opticmos::Channel* channel);
    void recordAll();
    void stopAll();
    void about();

    void refreshFast();
    void refreshSlow();
    void refreshSystemInfo();
    void saveConfig();
    bool waitForFinalization();

    opticmos::Engine& engine_;
    std::vector<ChannelTile*> tiles_;
    QScrollArea* scroll_ = nullptr;
    QWidget* gridHost_ = nullptr;
    QGridLayout* grid_ = nullptr;
    QLabel* emptyState_ = nullptr;
    QComboBox* columns_ = nullptr;
    QLabel* clock_ = nullptr;
    QLabel* gpu_ = nullptr;
    QLabel* statusChannels_ = nullptr;
    QLabel* statusDisk_ = nullptr;
    QDockWidget* logDock_ = nullptr;
    TransportBar* transport_ = nullptr;
    int placedColumns_ = -1;
    bool relayoutPending_ = false;
};
