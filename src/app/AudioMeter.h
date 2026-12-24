#pragma once

#include <QElapsedTimer>
#include <QWidget>

#include <array>

// Vertical peak meters (-60..0 dBFS) with broadcast-style ballistics: instant
// attack, 20 dB/s fall-back and a 1.5 s peak hold.
class AudioMeter : public QWidget {
    Q_OBJECT
public:
    explicit AudioMeter(QWidget* parent = nullptr);

    // `peakDb` holds the peak of each channel since the previous call.
    void setLevels(const std::array<float, 16>& peakDb, int channels);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {sizeHint().width(), 0}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    int channels_ = 0;
    std::array<float, 16> level_{};
    std::array<float, 16> hold_{};
    std::array<qint64, 16> holdSince_{};
    QElapsedTimer clock_;
    qint64 lastMs_ = 0;
};
