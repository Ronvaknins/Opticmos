#pragma once

#include "core/Engine.h"

#include <QMainWindow>

#include <vector>

class ChannelTile;
class QAction;
class QComboBox;
class QDockWidget;
class QLabel;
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

    ChannelTile* createTile(opticmos::Channel* channel);
    // Divides the visible area evenly among all tiles; the grid never scrolls.
    void relayout();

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
    QWidget* gridHost_ = nullptr;
    QLabel* emptyState_ = nullptr;
    QComboBox* columns_ = nullptr;
    QLabel* clock_ = nullptr;
    QLabel* gpu_ = nullptr;
    QLabel* statusChannels_ = nullptr;
    QLabel* statusDisk_ = nullptr;
    QDockWidget* logDock_ = nullptr;
    TransportBar* transport_ = nullptr;
    int meterWidth_ = 0;  // widest meter at the last relayout
};
