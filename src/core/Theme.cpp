#include "core/Theme.h"

#include "core/Platform.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSettings>
#include <QStyleFactory>
#include <QStyleHints>

namespace mt::theme {

namespace {

Appearance g_current;

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}

bool systemPrefersDark()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light)
        return false;
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
        return true;
#endif
    return true;
}

void setColors(const Appearance &a)
{
    const bool dark = a.mode == Mode::Dark || (a.mode == Mode::System && systemPrefersDark());
    AccentPreset preset = accentPresets().first();
    for (const AccentPreset &p : accentPresets())
        if (p.id == a.accent)
            preset = p;
    accent = preset.primary;
    accentAlt = preset.secondary;
    if (dark) {
        background = QColor(0x0E, 0x10, 0x17);
        sidebar = QColor(0x12, 0x14, 0x1D);
        surface = QColor(0x17, 0x1A, 0x24);
        surfaceRaised = QColor(0x1E, 0x22, 0x2F);
        border = QColor(0x2A, 0x2F, 0x3E);
        text = QColor(0xE8, 0xEA, 0xF2);
        textMuted = QColor(0x8B, 0x91, 0xA6);
        onAccent = QColor(Qt::white);
        success = QColor(0x34, 0xD3, 0x99);
        warning = QColor(0xFB, 0xBF, 0x24);
        danger = QColor(0xF8, 0x71, 0x71);
    } else {
        background = QColor(0xF4, 0xF5, 0xF9);
        sidebar = QColor(0xFF, 0xFF, 0xFF);
        surface = QColor(0xFF, 0xFF, 0xFF);
        surfaceRaised = QColor(0xEE, 0xF0, 0xF6);
        border = QColor(0xDD, 0xE1, 0xEA);
        text = QColor(0x17, 0x1A, 0x26);
        textMuted = QColor(0x64, 0x6B, 0x80);
        onAccent = accent.darker(115);
        accentAlt = accentAlt.darker(125); // meilleur contraste des liens sur fond clair
        success = QColor(0x05, 0x96, 0x69);
        warning = QColor(0xB4, 0x53, 0x09);
        danger = QColor(0xDC, 0x26, 0x26);
    }
}

double textScale(TextSize s)
{
    switch (s) {
    case TextSize::Small: return 0.9;
    case TextSize::Large: return 1.15;
    case TextSize::Normal: break;
    }
    return 1.0;
}

} // namespace

QVector<AccentPreset> accentPresets()
{
    return {
        {"violet", QObject::tr("Violet néon"), QColor(0x8B, 0x5C, 0xF6), QColor(0x22, 0xD3, 0xEE)},
        {"blue", QObject::tr("Bleu océan"), QColor(0x3B, 0x82, 0xF6), QColor(0x06, 0xB6, 0xD4)},
        {"emerald", QObject::tr("Émeraude"), QColor(0x10, 0xB9, 0x81), QColor(0x84, 0xCC, 0x16)},
        {"pink", QObject::tr("Rose fluo"), QColor(0xEC, 0x48, 0x99), QColor(0xF5, 0x9E, 0x0B)},
        {"orange", QObject::tr("Coucher de soleil"), QColor(0xF9, 0x73, 0x16), QColor(0xEA, 0xB3, 0x08)},
        {"red", QObject::tr("Rouge rubis"), QColor(0xEF, 0x44, 0x44), QColor(0xF9, 0x73, 0x16)},
        {"teal", QObject::tr("Lagon"), QColor(0x14, 0xB8, 0xA6), QColor(0x38, 0xBD, 0xF8)},
    };
}

Appearance Appearance::load()
{
    QSettings s;
    Appearance a;
    a.mode = Mode(qBound(0, s.value("appearance/mode", 0).toInt(), 2));
    a.accent = s.value("appearance/accent", a.accent).toString();
    a.textSize = TextSize(qBound(0, s.value("appearance/textSize", 1).toInt(), 2));
    a.compact = s.value("appearance/compact", false).toBool();
    a.animations = s.value("appearance/hover", true).toBool();
    return a;
}

void Appearance::save() const
{
    QSettings s;
    s.setValue("appearance/mode", int(mode));
    s.setValue("appearance/accent", accent);
    s.setValue("appearance/textSize", int(textSize));
    s.setValue("appearance/compact", compact);
    s.setValue("appearance/hover", animations);
}

bool Appearance::operator==(const Appearance &o) const
{
    return mode == o.mode && accent == o.accent && textSize == o.textSize && compact == o.compact
        && animations == o.animations;
}

const Appearance &current()
{
    return g_current;
}

bool isDark()
{
    return text.lightness() > background.lightness();
}

QString rgb(const QColor &c)
{
    return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}

QString styleSheet(const Appearance &appearance)
{
    // Les couleurs sont injectées depuis Theme.h pour garder une seule source de vérité.
    QString qss = R"QSS(
* { outline: none; }
QWidget { color: @text; font-size: 10pt; }
QMainWindow, #PageRoot, #Pages, QScrollArea, QScrollArea > QWidget > QWidget { background: @background; }
QToolTip { background: @raised; color: @text; border: 1px solid @border; padding: 6px 8px; border-radius: 6px; }

/* ---------- Barre latérale ---------- */
#Sidebar { background: @sidebar; border-right: 1px solid @border; }
#SidebarBrand { font-size: 15pt; font-weight: 700; color: @text; }
#SidebarSection { color: @muted; font-size: 8pt; font-weight: 700; letter-spacing: 1px; padding: 14px 12px 4px 12px; }
#SidebarVersion { color: @muted; font-size: 8pt; }
QPushButton#SidebarGroup {
    color: @muted; font-size: 8pt; font-weight: 700; letter-spacing: 1px; text-align: left;
    padding: 12px 8px 4px 8px; border: none; border-radius: 0; background: transparent;
}
QPushButton#SidebarGroup:hover { color: @text; }
QPushButton#SidebarGroup:disabled { color: @muted; }
QToolButton#NavButton[favorite="true"] { color: @text; }
QToolButton#NavButton {
    text-align: left; padding: 9px 12px; border-radius: 9px; border: none;
    color: @muted; background: transparent; font-weight: 600;
}
QToolButton#NavButton:hover { background: @raised; color: @text; }
QToolButton#NavButton:checked {
    color: @onAccentNav;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 rgba(@accentRgb,0.35), stop:1 rgba(@cyanRgb,0.12));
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
#CategoryTitle { font-size: 14pt; font-weight: 700; color: @text; }
QToolButton#FavStar { border: none; background: transparent; padding: 2px; border-radius: 8px; }
QToolButton#FavStar:hover { background: @raised; }
QLineEdit#SearchField { padding: 9px 12px; border-radius: 11px; font-size: 11pt; }
QListWidget#SettingsNav { background: @surface; border: 1px solid @border; border-radius: 14px; padding: 6px; }
QListWidget#SettingsNav::item { padding: 9px 10px; margin: 1px 0; font-weight: 600; }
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
QPushButton:disabled { color: @disabled; }
QPushButton[primary="true"] {
    border: none; color: #FFFFFF;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 @accent, stop:1 @cyanDeep);
}
QPushButton[primary="true"]:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 @accentLight, stop:1 @cyan); }
QPushButton[primary="true"]:disabled { background: @border; color: @muted; }
QPushButton[danger="true"]:hover { border-color: @danger; color: @danger; }
QPushButton[flat="true"] { background: transparent; border: none; padding: 6px; }
QPushButton[flat="true"]:hover { background: @raised; }

/* ---------- Champs ---------- */
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background: @background; border: 1px solid @border; border-radius: 8px;
    padding: 6px 9px; color: @text; selection-background-color: @accent;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus { border-color: @accent; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: @disabled; }
QComboBox::drop-down { border: none; width: 22px; }
QComboBox QAbstractItemView {
    background: @raised; border: 1px solid @border; border-radius: 8px; padding: 4px;
    selection-background-color: rgba(@accentRgb,0.35); color: @text;
}
QPlainTextEdit#Command { font-family: "Cascadia Mono", "Consolas", "DejaVu Sans Mono", monospace; font-size: 9pt; color: @code; }
QCheckBox { spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid @border; background: @background; }
QCheckBox::indicator:checked { background: @accent; border-color: @accent; }

/* ---------- Listes & tableaux ---------- */
QListView, QTableWidget, QTreeView { background: transparent; border: none; }
QTableWidget { gridline-color: transparent; selection-background-color: rgba(@accentRgb,0.22); selection-color: @text; }
QTableWidget::item { padding: 6px; border-bottom: 1px solid @border; }
QHeaderView::section { background: transparent; color: @muted; border: none; border-bottom: 1px solid @border; padding: 6px; font-weight: 700; font-size: 8pt; }
QProgressBar { background: @background; border: 1px solid @border; border-radius: 6px; text-align: center; color: @text; font-size: 8pt; }
QProgressBar::chunk { border-radius: 5px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 @accent, stop:1 @cyan); }

/* ---------- Barres de défilement ---------- */
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: @border; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: @muted; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle:horizontal { background: @border; border-radius: 4px; min-width: 30px; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }

/* ---------- Curseurs & onglets ---------- */
QSlider::groove:horizontal { height: 4px; background: @border; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @accent; border-radius: 2px; }
QSlider[bipolar="true"]::sub-page:horizontal { background: @border; }
QSlider::handle:horizontal { background: @text; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
QSlider::handle:horizontal:hover { background: @accentLight; }
QSlider::handle:horizontal:disabled { background: @border; }
QTabWidget::pane { border: none; top: -1px; }
QTabBar::tab { background: transparent; color: @muted; padding: 8px 14px; border: none; border-bottom: 2px solid transparent; font-weight: 600; }
QTabBar::tab:selected { color: @text; border-bottom: 2px solid @accent; }
QTabBar::tab:hover { color: @text; }
QListWidget { background: transparent; border: none; }
QListWidget::item { border-radius: 8px; padding: 4px; color: @text; }
QListWidget::item:selected { background: rgba(@accentRgb,0.28); }
QListWidget::item:hover { background: @raised; }
QToolButton { background: transparent; border: none; border-radius: 7px; padding: 5px; color: @text; }
QToolButton:hover { background: @raised; }
QToolButton:checked { background: rgba(@accentRgb,0.30); }
QToolButton:disabled { color: @disabled; }
#EditorPanel { background: @surface; border: 1px solid @border; border-radius: 12px; }
#FilterTile { background: transparent; border: 2px solid transparent; border-radius: 8px; padding: 2px; color: @text; font-size: 8pt; }
#FilterTile:hover { border-color: @border; }
#FilterTile:checked { border-color: @accent; background: rgba(@accentRgb,0.18); }
#Timecode { font-family: "Cascadia Mono", "Consolas", "DejaVu Sans Mono", monospace; font-size: 10pt; color: @text; }
QSplitter::handle { background: transparent; }
QMenu { background: @raised; border: 1px solid @border; border-radius: 8px; padding: 4px; }
QMenu::item { padding: 6px 18px 6px 10px; border-radius: 6px; }
QMenu::item:selected { background: rgba(@accentRgb,0.30); }
QMenu::separator { height: 1px; background: @border; margin: 4px 6px; }
QStatusBar { background: @sidebar; color: @muted; border-top: 1px solid @border; }
QMessageBox { background: @surface; }
)QSS";
    if (platform::isMobile()) {
        // Téléphone : barre du haut, menu escamotable et cibles tactiles plus grandes.
        qss += QStringLiteral(
            "#MobileBar { background: @sidebar; border-bottom: 1px solid @border; }"
            " QToolButton#MobileBarButton { font-size: 13pt; padding: 2px 8px; }"
            " #MobileTitle { font-size: 11pt; font-weight: 700; color: @text; }"
            " #DrawerScrim { background: rgba(0,0,0,0.45); }"
            " QScrollArea#Drawer { background: @sidebar; border-right: 1px solid @border; }"
            " QPushButton, QComboBox, QLineEdit, QAbstractSpinBox { min-height: 34px; }"
            " QToolButton#NavButton { min-height: 38px; }"
            " QToolButton#NavButton[desktopOnly=\"true\"] { color: @disabled; }"
            " QCheckBox::indicator, QRadioButton::indicator { width: 22px; height: 22px; }"
            " QTabBar::tab { min-height: 34px; }"
            " QScrollBar:vertical { width: 6px; } QScrollBar:horizontal { height: 6px; }");
    }
    const bool dark = isDark();
    const QList<QPair<QString, QString>> vars{
        // Les noms longs d'abord, pour ne pas remplacer un préfixe.
        {"@accentLight", accent.lighter(115).name()},
        {"@accentRgb", rgb(accent)},
        {"@cyanDeep", accentAlt.darker(110).name()},
        {"@cyanRgb", rgb(accentAlt)},
        {"@onAccentNav", onAccent.name()},
        {"@background", background.name()}, {"@sidebar", sidebar.name()}, {"@surface", surface.name()},
        {"@raised", surfaceRaised.name()}, {"@border", border.name()}, {"@text", text.name()},
        {"@muted", textMuted.name()}, {"@accent", accent.name()}, {"@cyan", accentAlt.name()},
        {"@success", success.name()}, {"@warning", warning.name()}, {"@danger", danger.name()},
        {"@disabled", mix(textMuted, background, 0.45).name()},
        {"@code", dark ? accent.lighter(150).name() : accent.darker(130).name()},
    };
    for (const auto &[name, value] : vars)
        qss.replace(name, value);

    // Taille du texte : toutes les tailles en points sont mises à l'échelle.
    const double scale = textScale(appearance.textSize) * platform::fontScale();
    if (!qFuzzyCompare(scale, 1.0)) {
        static const QRegularExpression pt(QStringLiteral("(\\d+(?:\\.\\d+)?)pt"));
        QString out;
        qsizetype last = 0;
        auto it = pt.globalMatch(qss);
        while (it.hasNext()) {
            const auto m = it.next();
            out += qss.mid(last, m.capturedStart() - last);
            out += QString::number(m.captured(1).toDouble() * scale, 'f', 1) + QStringLiteral("pt");
            last = m.capturedEnd();
        }
        out += qss.mid(last);
        qss = out;
    }
    if (appearance.compact) {
        qss += QStringLiteral(
            "QPushButton { padding: 5px 10px; } QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { padding: 3px 7px; }"
            " QToolButton#NavButton { padding: 6px 10px; } QGroupBox { padding: 12px 8px 8px 8px; }");
    }
    if (!appearance.animations) {
        qss += QStringLiteral("#ToolCard:hover { border: 1px solid @b; background: @s; }")
                   .replace("@b", border.name())
                   .replace("@s", surface.name());
    }
    return qss;
}

void apply(QApplication &app, const Appearance &appearance)
{
    g_current = appearance;
    setColors(appearance);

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
    p.setColor(QPalette::Light, surfaceRaised);
    p.setColor(QPalette::Mid, border);
    p.setColor(QPalette::Dark, border);
    p.setColor(QPalette::ToolTipBase, surfaceRaised);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, textMuted);
    p.setColor(QPalette::Link, accentAlt);
    p.setColor(QPalette::Disabled, QPalette::Text, mix(textMuted, background, 0.45));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, mix(textMuted, background, 0.45));
    app.setPalette(p);

    QFont font = app.font();
#ifdef Q_OS_WIN
    font.setFamily(QStringLiteral("Segoe UI"));
#endif
    font.setPointSizeF(10 * textScale(appearance.textSize) * platform::fontScale());
    app.setFont(font);

    app.setStyleSheet(styleSheet(appearance));
}

} // namespace mt::theme
