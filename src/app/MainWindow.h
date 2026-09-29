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
    void buildMenus();
    void buildStatusBar();

    ChannelTile* createTile(opticmos::Channel* channel);
    void relayout();
    int columnCount() const;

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
    int lastColumns_ = -1;
};
