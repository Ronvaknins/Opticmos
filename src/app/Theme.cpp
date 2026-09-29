#include "Theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>

namespace theme {

QString monoFontFamily() {
    static const QString family = [] {
        const QStringList families = QFontDatabase::families();
        for (const char* f : {"Cascadia Mono", "Consolas", "DejaVu Sans Mono"})
            if (families.contains(QString::fromLatin1(f))) return QString::fromLatin1(f);
        return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    }();
    return family;
}

void apply(QApplication& app) {
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kPanel);
    p.setColor(QPalette::AlternateBase, kTile);
    p.setColor(QPalette::ToolTipBase, kControl);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::PlaceholderText, kMuted);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, kControl);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, kAccent);
    p.setColor(QPalette::Mid, kBorder);
    p.setColor(QPalette::Dark, kWindow);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, kMuted.darker(130));
    app.setPalette(p);

    QFont font = app.font();
    font.setFamily(QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.5);
    app.setFont(font);

    const QString qss = QStringLiteral(R"(
QMainWindow, QDialog { background: %1; }
QToolBar { background: %2; border: none; border-bottom: 1px solid %5; spacing: 6px; padding: 6px 8px; }
QToolBar QToolButton { color: %6; background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 5px 10px; }
QToolBar QToolButton:hover { background: %4; border-color: %5; }
QToolBar QToolButton:pressed { background: %5; }
QStatusBar { background: %2; border-top: 1px solid %5; color: %7; }
QStatusBar QLabel { color: %7; padding: 0 8px; }
QMenuBar { background: %2; color: %6; }
QMenuBar::item:selected { background: %4; }
QMenu { background: %2; border: 1px solid %5; color: %6; }
QMenu::item { padding: 5px 24px 5px 20px; }
QMenu::item:selected { background: %4; }
QMenu::separator { height: 1px; background: %5; margin: 4px 8px; }

QPushButton { background: %4; color: %6; border: 1px solid %5; border-radius: 4px; padding: 5px 14px; }
QPushButton:hover { background: #3c4046; border-color: #4a4e55; }
QPushButton:pressed { background: %5; }
QPushButton:disabled { color: #5d6167; background: #2e3034; border-color: #35383d; }
QPushButton:default { border-color: %8; }

QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox { background: %2; color: %6; border: 1px solid %5; border-radius: 4px; padding: 4px 6px; selection-background-color: %8; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus { border-color: %8; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled { color: #5d6167; }
QComboBox QAbstractItemView { background: %2; border: 1px solid %5; selection-background-color: %4; outline: none; }
QCheckBox { color: %6; spacing: 8px; }

QTabWidget::pane { border: 1px solid %5; border-radius: 4px; top: -1px; background: %3; }
QTabBar::tab { background: %2; color: %7; border: 1px solid %5; border-bottom: none; padding: 6px 16px; margin-right: 2px; border-top-left-radius: 4px; border-top-right-radius: 4px; }
QTabBar::tab:selected { background: %3; color: %6; }
QTabBar::tab:hover { color: %6; }

QGroupBox { border: 1px solid %5; border-radius: 4px; margin-top: 14px; padding-top: 8px; color: %7; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }

QScrollArea { background: %1; border: none; }
QScrollBar:vertical { background: %1; width: 12px; margin: 0; }
QScrollBar::handle:vertical { background: %4; min-height: 30px; border-radius: 5px; margin: 2px; }
QScrollBar:horizontal { background: %1; height: 12px; margin: 0; }
QScrollBar::handle:horizontal { background: %4; min-width: 30px; border-radius: 5px; margin: 2px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }

QDockWidget { color: %7; titlebar-close-icon: none; }
QDockWidget::title { background: %2; padding: 5px 8px; border-top: 1px solid %5; }
QPlainTextEdit { background: #1a1b1e; color: %6; border: none; }
QToolTip { background: %4; color: %6; border: 1px solid %5; padding: 4px; }

#ChannelTile { background: %3; border: 1px solid %5; border-radius: 6px; }
#ChannelTile[recording="true"] { border: 1px solid %9; }
#ChannelTile[failed="true"] { border: 1px solid #b07a12; }
#TileName { color: %6; font-weight: 600; font-size: 11pt; }
#TileSource { color: %7; }
#TileInfo { color: %7; }
#TileElapsed { color: %6; font-size: 15pt; }
#TileElapsed[recording="true"] { color: %9; }
#TileWarning { color: #e3a008; }
#StatePill { border-radius: 9px; padding: 1px 9px; font-size: 8pt; font-weight: 700; color: #111; }
#RecButton { background: #3a2527; border-color: #6b3035; color: #f2c9cb; font-weight: 600; }
#RecButton:hover { background: #4a2a2d; }
#RecButton[recording="true"] { background: %9; border-color: %9; color: white; }
#IconButton { padding: 5px; min-width: 26px; }
#EmptyState { color: %7; font-size: 12pt; }
#Clock { color: %6; font-size: 13pt; padding: 0 10px; }
#GpuLabel { color: %7; padding: 0 10px; }
#Hint { color: %7; }
)")
                            .arg(kWindow.name(), kPanel.name(), kTile.name(), kControl.name(), kBorder.name(), kText.name(),
                                 kMuted.name(), kAccent.name(), kRecord.name());
    app.setStyleSheet(qss);
}

} // namespace theme
