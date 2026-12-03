#include "core/Theme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

namespace mt::theme {

namespace {

QString styleSheet()
{
    // Les couleurs sont injectées depuis Theme.h pour garder une seule source de vérité.
    QString qss = QStringLiteral(R"QSS(
* { outline: none; }
QWidget { color: @text; font-size: 10pt; }
QMainWindow, #PageRoot, #Pages, QScrollArea, QScrollArea > QWidget > QWidget { background: @background; }
QToolTip { background: @raised; color: @text; border: 1px solid @border; padding: 6px 8px; border-radius: 6px; }

/* ---------- Barre latérale ---------- */
#Sidebar { background: @sidebar; border-right: 1px solid @border; }
#SidebarBrand { font-size: 15pt; font-weight: 700; color: @text; }
#SidebarSection { color: @muted; font-size: 8pt; font-weight: 700; letter-spacing: 1px; padding: 14px 12px 4px 12px; }
#SidebarVersion { color: @muted; font-size: 8pt; }
QToolButton#NavButton {
    text-align: left; padding: 9px 12px; border-radius: 9px; border: none;
    color: @muted; background: transparent; font-weight: 600;
}
QToolButton#NavButton:hover { background: @raised; color: @text; }
QToolButton#NavButton:checked {
    color: #FFFFFF;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 rgba(139,92,246,0.35), stop:1 rgba(34,211,238,0.12));
}

/* ---------- Titres ---------- */
#PageTitle { font-size: 20pt; font-weight: 700; color: @text; }
#PageSubtitle { color: @muted; font-size: 10pt; }
#SectionTitle { font-size: 11pt; font-weight: 700; color: @text; }
#Muted { color: @muted; }
#HeroTitle { font-size: 30pt; font-weight: 800; color: @text; }
#HeroTagline { font-size: 12pt; color: @muted; }

/* ---------- Cartes ---------- */
#Card, QGroupBox { background: @surface; border: 1px solid @border; border-radius: 14px; }
QGroupBox { margin-top: 18px; padding: 16px 12px 12px 12px; font-weight: 700; }
QGroupBox::title { subcontrol-origin: margin; left: 14px; top: 2px; padding: 0 4px; color: @muted; font-size: 8pt; letter-spacing: 1px; }
#ToolCard { background: @surface; border: 1px solid @border; border-radius: 16px; }
#ToolCard:hover { border: 1px solid @accent; background: @raised; }
#ToolCardTitle { font-size: 13pt; font-weight: 700; }
#ToolCardLink { color: @cyan; font-weight: 600; }
#ComingSoonCard { background: transparent; border: 1px dashed @border; border-radius: 16px; }

/* ---------- Pastilles ---------- */
#Pill { border-radius: 10px; padding: 3px 10px; font-weight: 600; font-size: 9pt; }
#Pill[state="ok"] { background: rgba(52,211,153,0.14); color: @success; }
#Pill[state="warn"] { background: rgba(251,191,36,0.14); color: @warning; }
#Pill[state="error"] { background: rgba(248,113,113,0.14); color: @danger; }
#WarningBox { background: rgba(251,191,36,0.10); border: 1px solid rgba(251,191,36,0.35); border-radius: 10px; color: @warning; padding: 8px 10px; }

/* ---------- Boutons ---------- */
QPushButton {
    background: @raised; border: 1px solid @border; border-radius: 9px;
    padding: 8px 14px; color: @text; font-weight: 600;
}
QPushButton:hover { border-color: @accent; }
QPushButton:pressed { background: @surface; }
QPushButton:disabled { color: #555B6E; border-color: #23273280; }
QPushButton[primary="true"] {
    border: none; color: #FFFFFF;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #8B5CF6, stop:1 #22B8E0);
}
QPushButton[primary="true"]:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #9D74F8, stop:1 #3FD0EE); }
QPushButton[primary="true"]:disabled { background: #2A2F3E; color: #6B7186; }
QPushButton[danger="true"]:hover { border-color: @danger; color: @danger; }
QPushButton[flat="true"] { background: transparent; border: none; padding: 6px; }
QPushButton[flat="true"]:hover { background: @raised; }

/* ---------- Champs ---------- */
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background: @background; border: 1px solid @border; border-radius: 8px;
    padding: 6px 9px; color: @text; selection-background-color: @accent;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: @accent; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #555B6E; }
QComboBox::drop-down { border: none; width: 22px; }
QComboBox QAbstractItemView {
    background: @raised; border: 1px solid @border; border-radius: 8px; padding: 4px;
    selection-background-color: rgba(139,92,246,0.35); color: @text;
}
QPlainTextEdit#Command { font-family: "Cascadia Mono", "Consolas", "DejaVu Sans Mono", monospace; font-size: 9pt; color: #A5B4FC; }
QCheckBox { spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid @border; background: @background; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; }

/* ---------- Listes & tableaux ---------- */
QListView, QTableWidget, QTreeView { background: transparent; border: none; }
QTableWidget { gridline-color: transparent; selection-background-color: rgba(139,92,246,0.22); selection-color: @text; }
QTableWidget::item { padding: 6px; border-bottom: 1px solid @border; }
QHeaderView::section { background: transparent; color: @muted; border: none; border-bottom: 1px solid @border; padding: 6px; font-weight: 700; font-size: 8pt; }
QProgressBar { background: @background; border: 1px solid @border; border-radius: 6px; text-align: center; color: @text; font-size: 8pt; }
QProgressBar::chunk { border-radius: 5px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #8B5CF6, stop:1 #22D3EE); }

/* ---------- Barres de défilement ---------- */
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: @border; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: #3A4054; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle:horizontal { background: @border; border-radius: 4px; min-width: 30px; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }

QSplitter::handle { background: transparent; }
QMenu { background: @raised; border: 1px solid @border; border-radius: 8px; padding: 4px; }
QMenu::item { padding: 6px 18px 6px 10px; border-radius: 6px; }
QMenu::item:selected { background: rgba(139,92,246,0.30); }
QMenu::separator { height: 1px; background: @border; margin: 4px 6px; }
QStatusBar { background: @sidebar; color: @muted; border-top: 1px solid @border; }
QMessageBox { background: @surface; }
)QSS");
    const QList<QPair<QString, QColor>> vars{
        {"@background", background}, {"@sidebar", sidebar}, {"@surface", surface},
        {"@raised", surfaceRaised}, {"@border", border}, {"@text", text},
        {"@muted", textMuted}, {"@accent", accent}, {"@cyan", accentAlt},
        {"@success", success}, {"@warning", warning}, {"@danger", danger},
    };
    for (const auto &[name, color] : vars)
        qss.replace(name, color.name());
    return qss;
}

} // namespace

void apply(QApplication &app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, background);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, background);
    p.setColor(QPalette::AlternateBase, surface);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, surfaceRaised);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, surfaceRaised);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, textMuted);
    p.setColor(QPalette::Link, accentAlt);
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(0x55, 0x5B, 0x6E));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x55, 0x5B, 0x6E));
    app.setPalette(p);

    QFont font = app.font();
#ifdef Q_OS_WIN
    font.setFamily(QStringLiteral("Segoe UI"));
#endif
    font.setPointSizeF(10);
    app.setFont(font);

    app.setStyleSheet(styleSheet());
}

} // namespace mt::theme
