#include "VtrKey.h"

#include "Theme.h"

#include <QLinearGradient>
#include <QPainter>

namespace {

// Cap colours sampled from a Betacam deck's front panel.
const QColor kFrame{0x12, 0x14, 0x15};  // darker than the UI, so keys look set into it
const QColor kCapWhite{0xd9, 0xda, 0xd8};
const QColor kCapRed{0xbe, 0x1a, 0x2c};
const QColor kCapBlue{0x0b, 0x6e, 0x90};
const QColor kInkDark{0x22, 0x24, 0x26};
const QColor kLampDark{0x5a, 0x14, 0x18};
const QColor kLampLit{0xff, 0x3b, 0x30};

constexpr int kKeyWidth = 58;    // full-size key
constexpr int kKeyHeight = 46;
constexpr int kLowKeyWidth = 84;  // key with its label on the cap
constexpr int kLowKeyHeight = 31;
constexpr int kLampSize = 7;
constexpr int kLampRow = kLampSize + 4;
constexpr int kLabelGap = 3;
constexpr int kGlyphGap = 7;  // between glyph and text on the cap

QColor mix(const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

} // namespace

VtrKey::VtrKey(const QString& text, Glyph glyph, Label label, QWidget* parent)
    : QAbstractButton(parent), glyph_(glyph), label_(label) {
    setText(text);
    setCursor(Qt::PointingHandCursor);
    // Reachable with Tab, but a click must not leave Space/Enter armed on a key.
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
}

void VtrKey::setGlyph(Glyph glyph) {
    if (glyph_ == glyph) return;
    glyph_ = glyph;
    update();
}

void VtrKey::setLamp(bool lit) {
    if (hasLamp_ && lit_ == lit) return;
    hasLamp_ = true;
    lit_ = lit;
    update();
}

QFont VtrKey::labelFont() const {
    QFont f = font();
    f.setPixelSize(11);
    f.setWeight(label_ == Label::OnKey ? QFont::Bold : QFont::DemiBold);
    f.setCapitalization(QFont::AllUppercase);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
    return f;
}

QSize VtrKey::sizeHint() const {
    if (label_ == Label::OnKey) return {kLowKeyWidth, kLowKeyHeight};
    const QFontMetrics fm(labelFont());
    return {std::max(kKeyWidth, fm.horizontalAdvance(text()) + 6), kLampRow + fm.height() + kLabelGap + kKeyHeight};
}

QRect VtrKey::frameRect() const {
    if (label_ == Label::OnKey) return rect();
    return {(width() - kKeyWidth) / 2, height() - kKeyHeight, kKeyWidth, kKeyHeight};
}

bool VtrKey::hitButton(const QPoint& pos) const { return frameRect().contains(pos); }

void VtrKey::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool onKey = label_ == Label::OnKey;
    const QRectF frame = frameRect();
    const int bezel = onKey ? 4 : 7;
    const QFont f = labelFont();
    const QFontMetrics fm(f);
    p.setFont(f);

    if (!onKey) {
        if (hasLamp_) {
            const QPointF c(width() / 2.0, kLampSize / 2.0 + 1.0);
            p.setPen(QPen(QColor(0, 0, 0, 150), 1));
            p.setBrush(lit_ ? kLampLit : kLampDark);
            p.drawEllipse(c, kLampSize / 2.0, kLampSize / 2.0);
            if (lit_) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(255, 255, 255, 190));
                p.drawEllipse(c + QPointF(-1.0, -1.0), 1.2, 1.2);
            }
        }
        p.setPen(theme::kText);
        p.drawText(QRect(0, kLampRow, width(), fm.height()), Qt::AlignCenter, text());
    }

    // Frame, recessed into the window with a faint lit lower lip.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 34));
    p.drawRoundedRect(frame.translated(0, 1).adjusted(0, 0, 0, -1), 3, 3);
    p.setBrush(hasFocus() ? theme::kAccent : kFrame);
    p.drawRoundedRect(frame.adjusted(0, 0, 0, -1), 3, 3);
    if (hasFocus()) {
        p.setBrush(kFrame);
        p.drawRoundedRect(frame.adjusted(2, 2, -2, -3), 2, 2);
    }

    // Cap: lit from the top left, sinking into its frame when pressed.
    QColor cap = glyph_ == Glyph::Record ? kCapRed : glyph_ == Glyph::Stop ? kCapBlue : kCapWhite;
    QColor ink = glyph_ == Glyph::Plus ? kInkDark : QColor(Qt::white);
    if (!isEnabled()) {
        cap = mix(cap, theme::kControl, 0.72);
        ink = mix(ink, cap, 0.6);
    } else if (isDown()) {
        cap = cap.darker(122);
    } else if (underMouse()) {
        cap = cap.lighter(110);
    }
    QRectF body = frame.adjusted(bezel, bezel - 1, -bezel, -bezel);
    p.setBrush(QColor(0x0c, 0x0e, 0x0f));
    p.drawRoundedRect(body.adjusted(-1, -1, 1, 2), 2, 2);
    if (isDown()) body.translate(0, 1);
    p.setBrush(cap.lighter(135));
    p.drawRoundedRect(body, 2, 2);
    const QRectF face = body.adjusted(onKey ? 2 : 3, onKey ? 1.5 : 2, 0, 0);
    QLinearGradient g(face.topLeft(), face.bottomLeft());
    g.setColorAt(0.0, cap.lighter(106));
    g.setColorAt(1.0, cap.darker(112));
    p.setBrush(g);
    p.drawRoundedRect(face, 1.5, 1.5);

    // Glyph, with the text beside it if it belongs on the cap and fits.
    const double r = onKey ? 4.5 : 5.5;
    QPointF c = face.center();
    const int textW = fm.horizontalAdvance(text());
    const double contentW = 2 * r + kGlyphGap + textW;
    if (onKey && contentW + 8 <= face.width()) {
        const double left = face.center().x() - contentW / 2;
        c.setX(left + r);
        p.setPen(ink);
        p.drawText(QRectF(left + 2 * r + kGlyphGap, face.top(), textW + 2, face.height()), Qt::AlignVCenter | Qt::AlignLeft, text());
        p.setPen(Qt::NoPen);
    }
    p.setBrush(ink);
    switch (glyph_) {
    case Glyph::Record: p.drawEllipse(c, r, r); break;
    case Glyph::Stop: p.drawRect(QRectF(c.x() - r + 0.5, c.y() - r + 0.5, 2 * r - 1, 2 * r - 1)); break;
    case Glyph::Plus:
        p.drawRect(QRectF(c.x() - 6, c.y() - 1.25, 12, 2.5));
        p.drawRect(QRectF(c.x() - 1.25, c.y() - 6, 2.5, 12));
        break;
    }
}
