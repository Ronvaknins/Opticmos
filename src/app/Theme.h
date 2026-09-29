#pragma once

#include <QColor>
#include <QString>

class QApplication;

// Dark gray broadcast-style theme. Colours are defined once here and used both
// by the stylesheet and by custom-painted widgets.
namespace theme {

inline const QColor kWindow{0x1e, 0x1f, 0x22};
inline const QColor kPanel{0x26, 0x28, 0x2b};
inline const QColor kTile{0x2b, 0x2d, 0x31};
inline const QColor kControl{0x34, 0x37, 0x3c};
inline const QColor kBorder{0x3d, 0x40, 0x46};
inline const QColor kText{0xdc, 0xde, 0xe1};
inline const QColor kMuted{0x8b, 0x90, 0x97};
inline const QColor kAccent{0x5b, 0x9c, 0xf5};
inline const QColor kRecord{0xe5, 0x48, 0x4d};
inline const QColor kOk{0x3f, 0xb9, 0x50};
inline const QColor kWarn{0xe3, 0xa0, 0x08};
inline const QColor kPreviewBg{0x0e, 0x0f, 0x10};

void apply(QApplication& app);
QString monoFontFamily();

} // namespace theme
