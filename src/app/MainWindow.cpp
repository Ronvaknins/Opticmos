#include "MainWindow.h"

#include "ChannelDialog.h"
#include "ChannelTile.h"
#include "ConfigStore.h"
#include "LogPanel.h"
#include "Theme.h"

#include "core/FileNaming.h"
#include "core/FormatCatalog.h"
#include "core/Log.h"
#include "core/Platform.h"
#include "core/sources/DeckLinkDevices.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QGridLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <set>

using namespace opticmos;

MainWindow::MainWindow(Engine& engine, QWidget* parent) : QMainWindow(parent), engine_(engine) {
    setWindowTitle(QStringLiteral("Opticmos"));
    setMinimumSize(900, 600);

    scroll_ = new QScrollArea(this);
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    gridHost_ = new QWidget(scroll_);
    auto* hostLayout = new QVBoxLayout(gridHost_);
    hostLayout->setContentsMargins(12, 12, 12, 12);
    grid_ = new QGridLayout;
    grid_->setSpacing(12);
    hostLayout->addLayout(grid_);
    emptyState_ = new QLabel(tr("No channels yet.\nClick \"Add channel\" to set up your first encoder."), gridHost_);
    emptyState_->setObjectName(QStringLiteral("EmptyState"));
    emptyState_->setAlignment(Qt::AlignCenter);
    emptyState_->setMinimumHeight(300);
    hostLayout->addWidget(emptyState_);
    hostLayout->addStretch(1);  // tiles stay at the top
    scroll_->setWidget(gridHost_);
    // Re-flow when the visible area changes (window resize, dock resize, scrollbar).
    scroll_->viewport()->installEventFilter(this);
    setCentralWidget(scroll_);

    logDock_ = new QDockWidget(tr("Log"), this);
    logDock_->setObjectName(QStringLiteral("LogDock"));
    logDock_->setWidget(new LogPanel(logDock_));
    logDock_->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    addDockWidget(Qt::BottomDockWidgetArea, logDock_);

    buildToolbar();
    buildMenus();
    buildStatusBar();

    for (Channel* ch : engine_.channels()) tiles_.push_back(createTile(ch));

    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("window/geometry")).toByteArray());
    restoreState(settings.value(QStringLiteral("window/state")).toByteArray());
    columns_->setCurrentIndex(std::clamp(settings.value(QStringLiteral("window/columns"), 0).toInt(), 0, columns_->count() - 1));
    if (!settings.contains(QStringLiteral("window/geometry"))) {
        resize(1600, 1000);
        resizeDocks({logDock_}, {150}, Qt::Vertical);
    }
    relayout();

    auto* fast = new QTimer(this);
    connect(fast, &QTimer::timeout, this, &MainWindow::refreshFast);
    fast->start(33);
    auto* slow = new QTimer(this);
    connect(slow, &QTimer::timeout, this, &MainWindow::refreshSlow);
    slow->start(250);
    auto* system = new QTimer(this);
    connect(system, &QTimer::timeout, this, &MainWindow::refreshSystemInfo);
    system->start(3000);
    refreshSlow();
    refreshSystemInfo();
}

void MainWindow::buildToolbar() {
    auto* tb = addToolBar(tr("Main"));
    tb->setObjectName(QStringLiteral("MainToolbar"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    tb->setIconSize(QSize(16, 16));

    auto* logo = new QLabel(tb);
    logo->setPixmap(QIcon(QStringLiteral(":/icons/logo.svg")).pixmap(QSize(26, 26)));
    logo->setContentsMargins(4, 0, 6, 0);
    tb->addWidget(logo);
    auto* title = new QLabel(QStringLiteral("OPTICMOS"), tb);
    title->setStyleSheet(QStringLiteral("font-weight:700; letter-spacing:3px; color:%1; padding-right:14px;").arg(theme::kText.name()));
    tb->addWidget(title);

    tb->addAction(QIcon(QStringLiteral(":/icons/add.svg")), tr("Add channel"), this, &MainWindow::addChannel);
    tb->addSeparator();
    tb->addAction(QIcon(QStringLiteral(":/icons/record.svg")), tr("Record all"), this, &MainWindow::recordAll);
    tb->addAction(QIcon(QStringLiteral(":/icons/stop.svg")), tr("Stop all"), this, &MainWindow::stopAll);
    tb->addSeparator();

    auto* layoutLabel = new QLabel(tr("  Layout "), tb);
    layoutLabel->setObjectName(QStringLiteral("Hint"));
    tb->addWidget(layoutLabel);
    columns_ = new QComboBox(tb);
    columns_->addItem(tr("Auto"), 0);
    for (int n = 1; n <= 6; ++n) columns_->addItem(tr("%1 per row").arg(n), n);
    connect(columns_, &QComboBox::currentIndexChanged, this, [this] {
        lastColumns_ = -1;
        relayout();
    });
    tb->addWidget(columns_);

    auto* spacer = new QWidget(tb);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);
    gpu_ = new QLabel(tb);
    gpu_->setObjectName(QStringLiteral("GpuLabel"));
    tb->addWidget(gpu_);
    clock_ = new QLabel(tb);
    clock_->setObjectName(QStringLiteral("Clock"));
    QFont mono(theme::monoFontFamily());
    mono.setPointSizeF(13);
    clock_->setFont(mono);
    tb->addWidget(clock_);
}

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&Add channel…"), QKeySequence::New, this, &MainWindow::addChannel);
    file->addSeparator();
    file->addAction(tr("&Record all"), QKeySequence(Qt::CTRL | Qt::Key_R), this, &MainWindow::recordAll);
    file->addAction(tr("&Stop all"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R), this, &MainWindow::stopAll);
    file->addSeparator();
    file->addAction(tr("Open &log folder"), this, [] {
        const auto path = Log::filePath();
        if (!path.empty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(path.parent_path().wstring())));
    });
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->addAction(logDock_->toggleViewAction());

    QMenu* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&About Opticmos"), this, &MainWindow::about);
}

void MainWindow::buildStatusBar() {
    statusChannels_ = new QLabel(this);
    statusDisk_ = new QLabel(this);
    statusBar()->addPermanentWidget(statusDisk_);
    statusBar()->addPermanentWidget(statusChannels_);
}

ChannelTile* MainWindow::createTile(Channel* channel) {
    auto* tile = new ChannelTile(channel, gridHost_);
    connect(tile, &ChannelTile::recordToggled, this, &MainWindow::toggleRecord);
    connect(tile, &ChannelTile::inputToggled, this, &MainWindow::toggleInput);
    connect(tile, &ChannelTile::editRequested, this, &MainWindow::editChannel);
    connect(tile, &ChannelTile::removeRequested, this, &MainWindow::removeChannel);
    connect(tile, &ChannelTile::openFolderRequested, this, &MainWindow::openFolder);
    return tile;
}

int MainWindow::columnCount() const {
    const int n = static_cast<int>(tiles_.size());
    if (n == 0) return 1;
    const int fixed = columns_->currentData().toInt();
    if (fixed > 0) return std::min(fixed, n);
    // Leave room for a vertical scrollbar so adding it does not flip the column count.
    const int byWidth = std::max(1, (scroll_->viewport()->width() - 24 - 14) / 420);
    const int square = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n))));
    return std::clamp(square, 1, byWidth);
}

void MainWindow::relayout() {
    const int cols = columnCount();
    if (cols == lastColumns_ && grid_->count() == static_cast<int>(tiles_.size())) return;
    lastColumns_ = cols;
    for (ChannelTile* t : tiles_) grid_->removeWidget(t);
    for (int c = 0; c < grid_->columnCount(); ++c) grid_->setColumnStretch(c, 0);
    for (size_t i = 0; i < tiles_.size(); ++i) {
        grid_->addWidget(tiles_[i], static_cast<int>(i) / cols, static_cast<int>(i) % cols, Qt::AlignTop);
        tiles_[i]->show();
    }
    for (int c = 0; c < cols; ++c) grid_->setColumnStretch(c, 1);
    emptyState_->setVisible(tiles_.empty());
}

bool MainWindow::eventFilter(QObject* watched, QEvent* e) {
    if (watched == scroll_->viewport() && e->type() == QEvent::Resize) relayout();
    return QMainWindow::eventFilter(watched, e);
}

// ---------------------------------------------------------------------------

void MainWindow::addChannel() {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    FormatCatalog::probeHardware();  // Usually finished already; blocks briefly otherwise.
    const auto devices = enumerateDeckLinkDevices();
    QApplication::restoreOverrideCursor();

    // Unique default name and, if present, the next DeckLink input not yet in use.
    std::set<std::string> names;
    std::set<int> usedInputs;
    for (Channel* ch : engine_.channels()) {
        const ChannelConfig c = ch->config();
        names.insert(c.name);
        if (c.source.type == SourceType::DeckLink) usedInputs.insert(c.source.deckLinkIndex);
    }
    int number = static_cast<int>(tiles_.size()) + 1;
    while (names.count(QStringLiteral("Channel %1").arg(number).toStdString())) ++number;
    ChannelConfig cfg = configstore::makeDefaultChannel(number);
    for (const auto& d : devices) {
        if (!usedInputs.count(d.index)) {
            cfg.source.type = SourceType::DeckLink;
            cfg.source.deckLinkIndex = d.index;
            cfg.source.deckLinkPersistentId = d.persistentId;
            break;
        }
    }

    ChannelDialog dlg(cfg, true, this);
    if (dlg.exec() != QDialog::Accepted) return;
    Channel* ch = engine_.addChannel(dlg.config());
    tiles_.push_back(createTile(ch));
    lastColumns_ = -1;
    relayout();
    ch->startInput();
    saveConfig();
}

void MainWindow::editChannel(Channel* channel) {
    if (channel->isRecording() || channel->isFinalizing()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    FormatCatalog::probeHardware();
    QApplication::restoreOverrideCursor();
    ChannelDialog dlg(channel->config(), false, this);
    if (dlg.exec() != QDialog::Accepted) return;
    if (!channel->setConfig(dlg.config())) {
        QMessageBox::warning(this, tr("Channel settings"), tr("Settings cannot be changed while recording."));
        return;
    }
    saveConfig();
}

void MainWindow::removeChannel(Channel* channel) {
    if (channel->isRecording() || channel->isFinalizing()) return;
    const QString name = QString::fromStdString(channel->name());
    if (QMessageBox::question(this, tr("Remove channel"), tr("Remove channel \"%1\"?").arg(name)) != QMessageBox::Yes)
        return;
    auto it = std::find_if(tiles_.begin(), tiles_.end(), [&](ChannelTile* t) { return t->channel() == channel; });
    if (it != tiles_.end()) {
        grid_->removeWidget(*it);
        delete *it;
        tiles_.erase(it);
    }
    engine_.removeChannel(channel->id());
    lastColumns_ = -1;
    relayout();
    saveConfig();
}

void MainWindow::toggleRecord(Channel* channel) {
    if (channel->isRecording()) {
        channel->stopRecording();
        return;
    }
    std::string error;
    if (!channel->startRecording(&error))
        QMessageBox::warning(this, tr("Cannot record"),
                             tr("%1: %2").arg(QString::fromStdString(channel->name()), QString::fromStdString(error)));
}

void MainWindow::toggleInput(Channel* channel) {
    if (channel->isRecording()) return;
    if (channel->inputRunning()) channel->stopInput();
    else channel->startInput();
}

void MainWindow::openFolder(Channel* channel) {
    const QString dir = QString::fromStdString(channel->config().output.directory);
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void MainWindow::recordWhenLive() {
    auto* timer = new QTimer(this);
    auto pending = std::make_shared<std::set<Channel*>>();
    for (ChannelTile* t : tiles_) pending->insert(t->channel());
    auto deadline = QDateTime::currentDateTime().addSecs(30);
    connect(timer, &QTimer::timeout, this, [this, timer, pending, deadline] {
        for (auto it = pending->begin(); it != pending->end();) {
            Channel* ch = *it;
            const ChannelStatus st = ch->status();
            if (st.inputState == SourceState::Running && st.msSinceLastFrame >= 0 && st.msSinceLastFrame < 1000) {
                if (!ch->isRecording()) ch->startRecording();
                it = pending->erase(it);
            } else {
                ++it;
            }
        }
        if (pending->empty() || QDateTime::currentDateTime() > deadline) {
            for (Channel* ch : *pending) logWarn("app", "[{}] Input not live; automatic recording skipped", ch->name());
            timer->deleteLater();
        }
    });
    timer->start(250);
}

void MainWindow::recordAll() {
    const int started = engine_.recordAll();
    statusBar()->showMessage(tr("Started %n recording(s)", nullptr, started), 4000);
}

void MainWindow::stopAll() {
    if (!engine_.anyRecording()) return;
    if (QMessageBox::question(this, tr("Stop all"), tr("Stop all recordings?")) != QMessageBox::Yes) return;
    engine_.stopAllRecordings();
}

void MainWindow::about() {
    const std::string dl = deckLinkDriverStatus();
    QMessageBox::about(
        this, tr("About Opticmos"),
        tr("<h3>Opticmos %1</h3>"
           "<p>Open-source multi-channel ingest recorder.</p>"
           "<p>%2<br>Qt %3<br>DeckLink: %4</p>"
           "<p>Licensed under the GNU General Public License v3 or later.</p>")
            .arg(QStringLiteral(OPTICMOS_VERSION), QString::fromStdString(ffmpegVersionString()), QString::fromLatin1(qVersion()),
                 dl.empty() ? tr("driver available") : QString::fromStdString(dl)));
}

// ---------------------------------------------------------------------------

void MainWindow::refreshFast() {
    for (ChannelTile* t : tiles_) t->refreshPreview();
}

void MainWindow::refreshSlow() {
    int recording = 0;
    for (ChannelTile* t : tiles_) {
        t->refreshStatus();
        if (t->channel()->isRecording()) ++recording;
    }
    clock_->setText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
    statusChannels_->setText(tr("%n channel(s)", nullptr, static_cast<int>(tiles_.size())) +
                             (recording ? tr(" · %1 recording").arg(recording) : QString()));
}

void MainWindow::refreshSystemInfo() {
    // GPU encoders detected at startup.
    if (FormatCatalog::probed()) {
        QStringList gpus;
        auto has = [](const char* e) { return FormatCatalog::availability(e) == Availability::Available; };
        if (has("h264_nvenc")) gpus << QStringLiteral("NVENC");
        if (has("h264_qsv")) gpus << QStringLiteral("Quick Sync");
        if (has("h264_amf")) gpus << QStringLiteral("AMF");
        gpu_->setText(gpus.isEmpty() ? tr("No GPU encoder") : tr("GPU: %1").arg(gpus.join(QStringLiteral(" · "))));
    } else {
        gpu_->setText(tr("Detecting GPU encoders…"));
    }

    // Lowest free space among all recording destinations.
    std::set<std::string> dirs;
    for (ChannelTile* t : tiles_) dirs.insert(t->channel()->config().output.directory);
    QString text;
    int64_t lowest = -1;
    for (const auto& d : dirs) {
        const int64_t free = platform::freeDiskBytes(utf8Path(d));
        if (free >= 0 && (lowest < 0 || free < lowest)) {
            lowest = free;
            text = tr("%1 free on %2").arg(QStringLiteral("%1 GB").arg(free / double(1LL << 30), 0, 'f', 1),
                                         QString::fromStdString(d).left(3));
        }
    }
    statusDisk_->setText(text);
    statusDisk_->setStyleSheet(lowest >= 0 && lowest < (50LL << 30) ? QStringLiteral("color:%1;").arg(theme::kWarn.name())
                                                                     : QString());
}

void MainWindow::saveConfig() {
    std::vector<ChannelConfig> configs;
    for (ChannelTile* t : tiles_) configs.push_back(t->channel()->config());
    QString error;
    if (!configstore::saveChannels(configs, &error))
        logError("app", "Could not save channel configuration: {}", error.toStdString());
}

bool MainWindow::waitForFinalization() {
    if (!engine_.anyFinalizing()) return true;
    QProgressDialog progress(tr("Finalizing recordings…"), QString(), 0, 0, this);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.show();
    while (engine_.anyFinalizing()) {
        QApplication::processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(30);
    }
    return true;
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (engine_.anyRecording()) {
        int recording = 0;
        for (ChannelTile* t : tiles_)
            if (t->channel()->isRecording()) ++recording;
        const auto answer = QMessageBox::warning(
            this, tr("Quit Opticmos"),
            tr("%n channel(s) are recording.\nStop all recordings and quit?", nullptr, recording),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            e->ignore();
            return;
        }
        engine_.stopAllRecordings();
    }
    waitForFinalization();
    saveConfig();

    QSettings settings;
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
    settings.setValue(QStringLiteral("window/columns"), columns_->currentIndex());
    e->accept();
}
