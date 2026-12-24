#include "MainWindow.h"

#include "ChannelDialog.h"
#include "ChannelTile.h"
#include "ConfigStore.h"
#include "LogPanel.h"
#include "Theme.h"
#include "TransportBar.h"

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
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QUrl>

#include <set>

using namespace opticmos;

MainWindow::MainWindow(Engine& engine, QWidget* parent) : QMainWindow(parent), engine_(engine) {
    setWindowTitle(QStringLiteral("Opticmos"));
    setMinimumSize(900, 600);

    // Tiles are placed by relayout(), not by a QLayout: a layout would impose
    // the tiles' size on the window, and here the window dictates theirs.
    gridHost_ = new QWidget(this);
    gridHost_->setMinimumHeight(120);
    gridHost_->installEventFilter(this);
    emptyState_ = new QLabel(tr("No channels yet.\nPress \"Add channel\" below to set up your first encoder."), gridHost_);
    emptyState_->setObjectName(QStringLiteral("EmptyState"));
    emptyState_->setAlignment(Qt::AlignCenter);
    setCentralWidget(gridHost_);

    logDock_ = new QDockWidget(tr("Log"), this);
    logDock_->setObjectName(QStringLiteral("LogDock"));
    logDock_->setWidget(new LogPanel(logDock_));
    logDock_->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    addDockWidget(Qt::BottomDockWidgetArea, logDock_);

    buildToolbar();
    buildTransport();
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

    // Poll previews at display rate: at 30 Hz a 25 fps source would show every
    // fifth frame twice as long as the others.
    auto* fast = new QTimer(this);
    fast->setTimerType(Qt::PreciseTimer);
    connect(fast, &QTimer::timeout, this, &MainWindow::refreshFast);
    fast->start(16);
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

    auto* logo = new QLabel(tb);
    logo->setPixmap(QIcon(QStringLiteral(":/icons/logo.svg")).pixmap(QSize(26, 26)));
    logo->setContentsMargins(4, 0, 6, 0);
    tb->addWidget(logo);
    auto* title = new QLabel(QStringLiteral("OPTICMOS"), tb);
    title->setStyleSheet(QStringLiteral("font-weight:700; letter-spacing:3px; color:%1; padding-right:14px;").arg(theme::kText.name()));
    tb->addWidget(title);

    auto* layoutLabel = new QLabel(tr("  Layout "), tb);
    layoutLabel->setObjectName(QStringLiteral("Hint"));
    tb->addWidget(layoutLabel);
    columns_ = new QComboBox(tb);
    columns_->addItem(tr("Auto"), 0);
    for (int n = 1; n <= 6; ++n) columns_->addItem(tr("%1 per row").arg(n), n);
    connect(columns_, &QComboBox::currentIndexChanged, this, &MainWindow::relayout);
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

void MainWindow::buildTransport() {
    // The bottom toolbar area sits below the docks, so the controls stay at the
    // very bottom whatever the log panel does.
    auto* tb = new QToolBar(tr("Transport"), this);
    tb->setObjectName(QStringLiteral("TransportToolbar"));
    tb->setMovable(false);
    tb->toggleViewAction()->setVisible(false);  // not offered in the context menu: always shown
    transport_ = new TransportBar(tb);
    tb->addWidget(transport_);
    addToolBar(Qt::BottomToolBarArea, tb);
    connect(transport_, &TransportBar::addChannelClicked, this, &MainWindow::addChannel);
    connect(transport_, &TransportBar::recordAllClicked, this, &MainWindow::recordAll);
    connect(transport_, &TransportBar::stopAllClicked, this, &MainWindow::stopAll);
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

void MainWindow::relayout() {
    constexpr int kMargin = 12;
    constexpr int kGap = 12;
    emptyState_->setVisible(tiles_.empty());
    emptyState_->setGeometry(gridHost_->rect());
    const QRect area = gridHost_->rect().adjusted(kMargin, kMargin, -kMargin, -kMargin);
    const int n = static_cast<int>(tiles_.size());
    if (n == 0 || area.isEmpty()) return;

    // All tiles share one arrangement, sized for the widest meter.
    meterWidth_ = 0;
    for (ChannelTile* t : tiles_) meterWidth_ = std::max(meterWidth_, t->meterWidth());
    auto rowsFor = [&](int cols) { return (n + cols - 1) / cols; };
    auto cellFor = [&](int cols) {
        return QSize((area.width() - kGap * (cols - 1)) / cols, (area.height() - kGap * (rowsFor(cols) - 1)) / rowsFor(cols));
    };

    // A chosen column count is honoured, or raised to the nearest one whose
    // cells are big enough to use. Auto (and windows too small for any usable
    // choice) takes the count that shows the largest video.
    const int fixed = columns_->currentData().toInt();
    const int first = fixed > 0 ? std::min(fixed, n) : 1;
    auto usable = [&](int c) {
        const QSize cell = cellFor(c);
        return cell.width() >= ChannelTile::kMinUsable.width() && cell.height() >= ChannelTile::kMinUsable.height();
    };
    int cols = first;
    if (fixed > 0)
        while (cols < n && !usable(cols)) ++cols;
    if (fixed == 0 || !usable(cols)) {
        double best = -1.0;
        for (int c = first; c <= n; ++c) {
            const double score = tiles_.front()->bestArrangement(cellFor(c), meterWidth_).score;
            if (score > best) {
                best = score;
                cols = c;
            }
        }
    }

    const int rows = rowsFor(cols);
    const ChannelTile::Arrangement arrangement = tiles_.front()->bestArrangement(cellFor(cols), meterWidth_);
    // Cell edges computed from the total, so rounding never leaves a gap at the border.
    auto edge = [](int start, int length, int count, int i) { return start + i * (length + kGap) / count; };
    for (int i = 0; i < n; ++i) {
        const int c = i % cols, r = i / cols;
        const int x = edge(area.left(), area.width(), cols, c), y = edge(area.top(), area.height(), rows, r);
        const QSize size(edge(area.left(), area.width(), cols, c + 1) - kGap - x,
                         edge(area.top(), area.height(), rows, r + 1) - kGap - y);
        tiles_[i]->arrange(QRect(QPoint(x, y), size), arrangement);
        tiles_[i]->show();
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* e) {
    if (watched == gridHost_ && e->type() == QEvent::Resize) relayout();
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
        delete *it;
        tiles_.erase(it);
    }
    engine_.removeChannel(channel->id());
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
    int meterWidth = 0;
    for (ChannelTile* t : tiles_) {
        t->refreshStatus();
        meterWidth = std::max(meterWidth, t->meterWidth());
        if (t->channel()->isRecording()) ++recording;
    }
    if (meterWidth != meterWidth_) relayout();  // an input changed its audio channel count
    transport_->setRecording(recording > 0);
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
