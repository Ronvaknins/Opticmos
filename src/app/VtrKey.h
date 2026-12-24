#pragma once

#include <QAbstractButton>

// A key in the style of a broadcast VTR front panel: a coloured cap set in a
// dark frame. The glyph decides the colour, as on the decks: red records, blue
// stops, white is everything else.
class VtrKey : public QAbstractButton {
    Q_OBJECT
public:
    enum class Glyph { Plus, Record, Stop };
    enum class Label {
        Above,   // full-size key with its label (and optional lamp) above it
        OnKey,   // low key for tight rows, label on the cap beside the glyph
    };

    VtrKey(const QString& text, Glyph glyph, Label label, QWidget* parent = nullptr);

    void setGlyph(Glyph glyph);
    // Shows a lamp above the label (Label::Above only), lit or dark.
    void setLamp(bool lit);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override;
    bool hitButton(const QPoint& pos) const override;

private:
    QFont labelFont() const;
    QRect frameRect() const;

    Glyph glyph_;
    Label label_;
    bool hasLamp_ = false;
    bool lit_ = false;
};
