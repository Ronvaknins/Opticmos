#pragma once

#include "core/Log.h"

#include <QWidget>

#include <deque>
#include <mutex>

class QComboBox;
class QPlainTextEdit;

// Shows the engine log live. Records are buffered by a log sink (any thread)
// and appended on the GUI thread by a timer, so logging never blocks on the UI.
class LogPanel : public QWidget {
    Q_OBJECT
public:
    explicit LogPanel(QWidget* parent = nullptr);
    ~LogPanel() override;

private:
    void flush();

    int sinkId_ = 0;
    std::mutex mutex_;
    std::deque<opticmos::LogRecord> pending_;
    QPlainTextEdit* view_;
    QComboBox* level_;
};
