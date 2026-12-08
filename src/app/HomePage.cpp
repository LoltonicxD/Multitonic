#include "app/HomePage.h"

#include "core/FFmpeg.h"
#include "core/Platform.h"
#include "core/ToolRegistry.h"
#include "core/Ui.h"

#include "core/AppEvents.h"

#include <QGridLayout>
#include <QLineEdit>
#include <QTimer>
#include <QToolButton>
#include <QMouseEvent>
#include <QScrollArea>

#include <functional>

namespace mt {

namespace {

// Carte cliquable présentant un outil, avec une étoile pour l'épingler en favori.
class ToolCard : public QFrame
{
public:
    ToolCard(const Tool &tool, std::function<void()> onClick, bool compact = false, bool desktopOnly = false,
             QWidget *parent = nullptr)
        : QFrame(parent), m_onClick(std::move(onClick))
    {
        setObjectName(QStringLiteral("ToolCard"));
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(compact ? 0 : 176);
        auto *v = new QVBoxLayout(this);
        if (compact)
            v->setContentsMargins(16, 14, 12, 14);
        else
            v->setContentsMargins(22, 20, 16, 20);
        v->setSpacing(compact ? 6 : 10);

        const QColor c = tool.accentColor();
        auto *badge = new QLabel;
        badge->setFixedSize(52, 52);
        badge->setAlignment(Qt::AlignCenter);
        badge->setPixmap(icons::pixmap(tool.iconName(), c, 26));
        badge->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,0.16); border-radius: 15px;")
                                 .arg(c.red()).arg(c.green()).arg(c.blue()));
        auto *title = ui::label(tool.name(), "ToolCardTitle");
        title->setWordWrap(true);

        const QString id = tool.id();
        const bool fav = ToolRegistry::isFavorite(id);
        auto *star = new QToolButton;
        star->setObjectName(QStringLiteral("FavStar"));
        star->setCursor(Qt::PointingHandCursor);
        star->setIcon(icons::icon(QStringLiteral("star"), fav ? QColor(0xFB, 0xBF, 0x24) : theme::textMuted, fav));
        star->setIconSize(QSize(20, 20));
        star->setToolTip(fav ? QObject::tr("Retirer des favoris") : QObject::tr("Ajouter aux favoris"));
        QObject::connect(star, &QToolButton::clicked, star, [id, fav] { ToolRegistry::setFavorite(id, !fav); });

        auto *row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(badge, 0, Qt::AlignTop);
        if (compact)
            row->addWidget(title, 1); // téléphone : icône, titre et étoile sur une ligne
        else
            row->addStretch(1);
        row->addWidget(star, 0, Qt::AlignTop);
        v->addLayout(row);
        if (!compact)
            v->addWidget(title);
        if (!desktopOnly || !compact) {
            auto *desc = ui::label(tool.description(), "Muted");
            desc->setWordWrap(true);
            v->addWidget(desc, 1);
        }
        auto *link = ui::label(desktopOnly ? QStringLiteral("💻  ") + platform::desktopOnlyMessage()
                                           : QObject::tr("Ouvrir  →"),
                               desktopOnly ? "Muted" : "ToolCardLink");
        v->addWidget(link);
    }

protected:
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->pos()) && m_onClick)
            m_onClick();
    }

private:
    std::function<void()> m_onClick;
};

} // namespace

HomePage::HomePage(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);

    const bool mobile = platform::isMobile();
    platform::enableTouchScrolling(scroll);
    if (mobile)
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    if (mobile) {
        v->setContentsMargins(14, 14, 14, 20);
        v->setSpacing(14);
    } else {
        v->setContentsMargins(48, 44, 48, 40);
        v->setSpacing(28);
    }

    // ----- Bandeau d'accueil -----
    auto *hero = new QFrame;
    hero->setObjectName(QStringLiteral("Hero"));
    hero->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    hero->setStyleSheet(QStringLiteral(
        "#Hero { border-radius: 22px; border: 1px solid %1;"
        " background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
        " stop:0 rgba(%2,0.28), stop:0.6 rgba(%2,0.08), stop:1 rgba(%3,0.18)); }")
                            .arg(theme::border.name(), theme::rgb(theme::accent), theme::rgb(theme::accentAlt)));
    auto *h = new QHBoxLayout(hero);
    if (mobile) {
        h->setContentsMargins(18, 16, 18, 16);
        h->setSpacing(14);
    } else {
        h->setContentsMargins(36, 32, 36, 32);
        h->setSpacing(28);
    }
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(mobile ? 56 : 112));
    logo->setStyleSheet(QStringLiteral("background: transparent;"));
    h->addWidget(logo, 0, Qt::AlignVCenter);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(6);
    auto *title = ui::label(QStringLiteral("Multitonic"), "HeroTitle");
    title->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *tagline = ui::label(mobile ? tr("Vos outils Multitonic dans la poche : suivi d'heures TempTaff, "
                                          "images, plans de feu et documents.")
                                     : tr("Votre boîte à outils multimédia : rangez, convertissez et montez "
                                          "vos vidéos, au même endroit."),
                              "HeroTagline");
    tagline->setWordWrap(true);
    tagline->setStyleSheet(QStringLiteral("background: transparent;"));
    texts->addStretch();
    texts->addWidget(title);
    texts->addWidget(tagline);
    auto *pills = new QHBoxLayout;
    m_ffmpegPill = new QLabel;
    pills->addWidget(m_ffmpegPill);
    auto *version = new QLabel;
    ui::setPillState(version, "ok", tr("Version %1").arg(QStringLiteral(MULTITONIC_VERSION)));
    version->setStyleSheet(QStringLiteral("background: rgba(%1,0.10); color: %2;")
                               .arg(theme::rgb(theme::text), theme::text.name()));
    pills->addWidget(version);
    pills->addStretch();
    texts->addSpacing(6);
    texts->addLayout(pills);
    texts->addStretch();
    h->addLayout(texts, 1);
    v->addWidget(hero);

    // ----- Recherche -----
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("SearchField"));
    m_search->setPlaceholderText(tr("Rechercher un outil (vidéo, pdf, heures, image…)"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(icons::icon(QStringLiteral("search"), theme::textMuted), QLineEdit::LeadingPosition);
    v->addWidget(m_search);

    // ----- Outils (reconstruits à chaque recherche ou changement de favoris) -----
    m_toolsLayout = new QVBoxLayout;
    m_toolsLayout->setContentsMargins(0, 0, 0, 0);
    v->addLayout(m_toolsLayout);
    v->addStretch();
    scroll->setWidget(content);

    connect(m_search, &QLineEdit::textChanged, this, &HomePage::rebuildTools);
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        // Entrée : ouvre le premier outil trouvé.
        for (const auto &tool : ToolRegistry::instance().tools())
            if (ToolRegistry::matches(*tool, m_search->text())) {
                emit toolActivated(tool->id());
                return;
            }
    });
    // En différé : l'étoile cliquée appartient à une carte que la reconstruction supprime.
    connect(AppEvents::instance(), &AppEvents::favoritesChanged, this, &HomePage::rebuildTools, Qt::QueuedConnection);
    rebuildTools();
    refreshStatus();
}

void HomePage::rebuildTools()
{
    if (m_toolsHost)
        m_toolsHost->deleteLater();
    m_toolsHost = new QWidget;
    m_toolsLayout->addWidget(m_toolsHost);
    auto *v = new QVBoxLayout(m_toolsHost);
    v->setContentsMargins(0, 0, 0, 0);
    const bool mobile = platform::isMobile();
    v->setSpacing(mobile ? 12 : 16);

    auto &reg = ToolRegistry::instance();
    const QString query = m_search->text().trimmed();

    // Une section : titre (+ sous-titre) puis une grille de cartes (une colonne sur téléphone).
    auto addSection = [&](const QString &iconName, const QString &title, const QString &subtitle,
                          const std::vector<Tool *> &tools, bool desktopOnlySection = false) {
        if (tools.empty())
            return;
        auto *head = new QHBoxLayout;
        head->setSpacing(10);
        if (!iconName.isEmpty()) {
            auto *ic = new QLabel;
            ic->setPixmap(icons::pixmap(iconName, theme::accent, 20));
            head->addWidget(ic);
        }
        head->addWidget(ui::label(title, mobile ? "SectionTitle" : "CategoryTitle"));
        if (!subtitle.isEmpty() && !mobile) {
            auto *sub = ui::label(QStringLiteral("·  ") + subtitle, "Muted");
            head->addWidget(sub);
        }
        head->addStretch();
        if (!mobile)
            v->addSpacing(6);
        v->addLayout(head);
        auto *grid = new QGridLayout;
        grid->setSpacing(mobile ? 10 : 16);
        const int cols = mobile ? 1 : 3;
        int i = 0;
        for (Tool *tool : tools) {
            const QString id = tool->id();
            const bool desktopOnly = mobile && (desktopOnlySection || !tool->availableOnMobile());
            grid->addWidget(new ToolCard(*tool, [this, id] { emit toolActivated(id); }, mobile, desktopOnly),
                            i / cols, i % cols);
            ++i;
        }
        for (int c = 0; c < cols; ++c)
            grid->setColumnStretch(c, 1);
        v->addLayout(grid);
    };
    // Téléphone : les outils réservés à l'ordinateur sont regroupés à la fin.
    auto usable = [mobile](Tool *t) { return !mobile || t->availableOnMobile(); };

    if (!query.isEmpty()) {
        std::vector<Tool *> found;
        for (const auto &t : reg.tools())
            if (ToolRegistry::matches(*t, query))
                found.push_back(t.get());
        if (found.empty()) {
            auto *none = ui::label(tr("Aucun outil ne correspond à « %1 ».").arg(query.toHtmlEscaped()), "Muted");
            none->setWordWrap(true);
            v->addWidget(none);
        } else {
            addSection(QStringLiteral("search"), tr("Résultats"), tr("%n outil(s) — Entrée pour ouvrir le premier",
                                                                     nullptr, int(found.size())),
                       found);
        }
        return;
    }

    std::vector<Tool *> favs;
    for (const QString &id : ToolRegistry::favorites())
        if (Tool *t = reg.find(id))
            favs.push_back(t);
    if (favs.empty()) {
        auto *hint = ui::label(tr("Astuce : cliquez sur l'étoile ☆ d'un outil pour l'épingler en haut de l'accueil "
                                  "et du menu."),
                               "Muted");
        hint->setWordWrap(true);
        v->addWidget(hint);
    } else {
        addSection(QStringLiteral("star"), tr("Favoris"), QString(), favs);
    }

    std::vector<Tool *> desktopOnly;
    for (const ToolCategory &cat : ToolRegistry::categories()) {
        std::vector<Tool *> tools;
        for (Tool *t : reg.toolsIn(cat.id)) {
            if (usable(t))
                tools.push_back(t);
            else
                desktopOnly.push_back(t);
        }
        addSection(cat.iconName, cat.name, cat.description, tools);
    }
    addSection(QStringLiteral("external"), tr("Sur ordinateur uniquement"),
               tr("Ces outils utilisent FFmpeg ou d'autres programmes."), desktopOnly, true);
}

void HomePage::refreshStatus()
{
    if (!platform::canRunExternalTools()) {
        ui::setPillState(m_ffmpegPill, "ok", tr("●  Version mobile"));
        return;
    }
    if (ffmpeg::isAvailable())
        ui::setPillState(m_ffmpegPill, "ok", tr("●  FFmpeg prêt"));
    else
        ui::setPillState(m_ffmpegPill, "error", tr("●  FFmpeg introuvable — voir Paramètres"));
}

} // namespace mt
