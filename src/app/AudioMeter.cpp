#include "AudioMeter.h"

#include "Theme.h"

#include <QPainter>

namespace {

constexpr float kFloorDb = -60.0f;
constexpr float kFallDbPerSec = 20.0f;
constexpr qint64 kHoldMs = 1500;

float toFraction(float db) { return std::clamp((db - kFloorDb) / -kFloorDb, 0.0f, 1.0f); }

} // namespace

AudioMeter::AudioMeter(QWidget* parent) : QWidget(parent) {
    level_.fill(kFloorDb);
    hold_.fill(kFloorDb);
    clock_.start();
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
}

QSize AudioMeter::sizeHint() const {
    const int n = std::max(2, channels_);
    const int bar = n > 8 ? 4 : 6;
    return {n * bar + (n - 1) * 2 + 6, 120};
}

void AudioMeter::setLevels(const std::array<float, 16>& peakDb, int channels) {
    const qint64 now = clock_.elapsed();
    const float dt = static_cast<float>(now - lastMs_) / 1000.0f;
    lastMs_ = now;

    if (channels != channels_) {
        channels_ = channels;
        updateGeometry();
    }
    for (int c = 0; c < 16; ++c) {
        const float in = c < channels ? peakDb[c] : kFloorDb;
        level_[c] = std::max(in, level_[c] - kFallDbPerSec * dt);
        if (level_[c] < kFloorDb) level_[c] = kFloorDb;
        if (in >= hold_[c] || now - holdSince_[c] > kHoldMs) {
            hold_[c] = std::max(in, kFloorDb);
            holdSince_[c] = now;
        }
    }
    update();
}

void AudioMeter::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme::kPreviewBg);
    const int n = std::max(1, channels_);
    if (channels_ == 0) return;

    const int gap = 2;
    const int top = 3;
    const int bottom = height() - 3;
    const int h = bottom - top;
    const int barW = std::max(2, (width() - 6 - gap * (n - 1)) / n);
    const int y18 = bottom - static_cast<int>(h * toFraction(-18.0f));
    const int y6 = bottom - static_cast<int>(h * toFraction(-6.0f));

    for (int c = 0; c < n; ++c) {
        const int x = 3 + c * (barW + gap);
        p.fillRect(x, top, barW, h, QColor(0x22, 0x24, 0x27));
        const int y = bottom - static_cast<int>(h * toFraction(level_[c]));
        // Green up to -18 dBFS (reference), amber to -6, red above.
        if (y < bottom) p.fillRect(x, std::max(y, y18), barW, bottom - std::max(y, y18), theme::kOk);
        if (y < y18) p.fillRect(x, std::max(y, y6), barW, y18 - std::max(y, y6), theme::kWarn);
        if (y < y6) p.fillRect(x, y, barW, y6 - y, theme::kRecord);

        if (hold_[c] > kFloorDb) {
            const int hy = bottom - static_cast<int>(h * toFraction(hold_[c]));
            p.fillRect(x, hy, barW, 2, hold_[c] > -6.0f ? theme::kRecord : theme::kText);
        }
    }
    // Reference marks.
    p.setPen(QColor(255, 255, 255, 40));
    p.drawLine(0, y18, width(), y18);
}
