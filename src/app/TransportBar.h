#pragma once

#include <QWidget>

class VtrKey;

// The main controls as VTR-style keys, centered at the bottom of the window.
// The lamp over RECORD ALL is lit while any channel is recording.
class TransportBar : public QWidget {
    Q_OBJECT
public:
    explicit TransportBar(QWidget* parent = nullptr);

    void setRecording(bool recording);

signals:
    void addChannelClicked();
    void recordAllClicked();
    void stopAllClicked();

private:
    VtrKey* record_;
};
