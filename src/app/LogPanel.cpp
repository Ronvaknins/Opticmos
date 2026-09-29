#include "LogPanel.h"

#include "Theme.h"

#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

using namespace opticmos;

LogPanel::LogPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* bar = new QHBoxLayout;
    bar->setContentsMargins(8, 4, 8, 4);
    level_ = new QComboBox(this);
    level_->addItem(tr("Errors and warnings"), static_cast<int>(LogLevel::Warn));
    level_->addItem(tr("Information"), static_cast<int>(LogLevel::Info));
    level_->addItem(tr("Debug"), static_cast<int>(LogLevel::Debug));
    level_->setCurrentIndex(1);
    auto* clear = new QPushButton(tr("Clear"), this);
    auto* openFile = new QPushButton(tr("Open log file"), this);
    bar->addWidget(new QLabel(tr("Show"), this));
    bar->addWidget(level_);
    bar->addStretch(1);
    bar->addWidget(clear);
    bar->addWidget(openFile);
    root->addLayout(bar);

    view_ = new QPlainTextEdit(this);
    view_->setReadOnly(true);
    view_->setMaximumBlockCount(5000);
    view_->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(theme::monoFontFamily());
    mono.setPointSizeF(9);
    view_->setFont(mono);
    root->addWidget(view_, 1);

    connect(clear, &QPushButton::clicked, view_, &QPlainTextEdit::clear);
    connect(openFile, &QPushButton::clicked, this, [] {
        const auto path = Log::filePath();
        if (!path.empty()) QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(path.wstring())));
    });
    // The panel filters what it shows; the engine (and log file) always keep
    // Info and above, plus Debug while "Debug" is selected.
    connect(level_, &QComboBox::currentIndexChanged, this, [this] {
        const bool debug = static_cast<LogLevel>(level_->currentData().toInt()) == LogLevel::Debug;
        Log::setLevel(debug ? LogLevel::Debug : LogLevel::Info);
    });

    sinkId_ = Log::addSink([this](const LogRecord& r) {
        std::lock_guard lock(mutex_);
        pending_.push_back(r);
        if (pending_.size() > 2000) pending_.pop_front();
    });

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &LogPanel::flush);
    timer->start(200);
}

LogPanel::~LogPanel() { Log::removeSink(sinkId_); }

void LogPanel::flush() {
    std::deque<LogRecord> batch;
    {
        std::lock_guard lock(mutex_);
        batch.swap(pending_);
    }
    if (batch.empty()) return;

    const auto minLevel = static_cast<LogLevel>(level_->currentData().toInt());
    QScrollBar* sb = view_->verticalScrollBar();
    const bool atBottom = sb->value() >= sb->maximum() - 4;
    for (const LogRecord& r : batch) {
        if (r.level < minLevel) continue;
        const QColor color = r.level >= LogLevel::Error  ? theme::kRecord
                             : r.level == LogLevel::Warn ? theme::kWarn
                             : r.level == LogLevel::Info ? theme::kText
                                                         : theme::kMuted;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(r.time.time_since_epoch()).count();
        const QString line = QStringLiteral("%1  %2  [%3] %4")
                                 .arg(QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("HH:mm:ss.zzz")),
                                      QString::fromLatin1(toString(r.level)).leftJustified(5),
                                      QString::fromStdString(r.category), QString::fromStdString(r.message));
        view_->appendHtml(QStringLiteral("<span style=\"color:%1; white-space:pre\">%2</span>")
                              .arg(color.name(), line.toHtmlEscaped()));
    }
    if (atBottom) sb->setValue(sb->maximum());
}
