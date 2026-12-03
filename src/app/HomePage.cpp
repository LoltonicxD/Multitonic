#include "app/HomePage.h"

#include "core/FFmpeg.h"
#include "core/ToolRegistry.h"
#include "core/Ui.h"

#include <QGridLayout>
#include <QMouseEvent>
#include <QScrollArea>

#include <functional>

namespace mt {

namespace {

// Carte cliquable présentant un outil.
class ToolCard : public QFrame
{
public:
    ToolCard(const Tool &tool, std::function<void()> onClick, QWidget *parent = nullptr)
        : QFrame(parent), m_onClick(std::move(onClick))
    {
        setObjectName(QStringLiteral("ToolCard"));
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(190);
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(22, 22, 22, 20);
        v->setSpacing(10);

        const QColor c = tool.accentColor();
        auto *badge = new QLabel;
        badge->setFixedSize(52, 52);
        badge->setAlignment(Qt::AlignCenter);
        badge->setPixmap(icons::pixmap(tool.iconName(), c, 26));
        badge->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,0.16); border-radius: 15px;")
                                 .arg(c.red()).arg(c.green()).arg(c.blue()));
        v->addWidget(badge);
        v->addWidget(ui::label(tool.name(), "ToolCardTitle"));
        auto *desc = ui::label(tool.description(), "Muted");
        desc->setWordWrap(true);
        v->addWidget(desc, 1);
        auto *link = ui::label(QObject::tr("Ouvrir  →"), "ToolCardLink");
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

    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(48, 44, 48, 40);
    v->setSpacing(28);

    // ----- Bandeau d'accueil -----
    auto *hero = new QFrame;
    hero->setObjectName(QStringLiteral("Hero"));
    hero->setStyleSheet(QStringLiteral(
        "#Hero { border-radius: 22px; border: 1px solid %1;"
        " background: qlineargradient(x1:0, y1:0, x2:1, y2:1,"
        " stop:0 rgba(%2,0.28), stop:0.6 rgba(%2,0.08), stop:1 rgba(%3,0.18)); }")
                            .arg(theme::border.name(), theme::rgb(theme::accent), theme::rgb(theme::accentAlt)));
    auto *h = new QHBoxLayout(hero);
    h->setContentsMargins(36, 32, 36, 32);
    h->setSpacing(28);
    auto *logo = new QLabel;
    logo->setPixmap(icons::logo(112));
    logo->setStyleSheet(QStringLiteral("background: transparent;"));
    h->addWidget(logo, 0, Qt::AlignVCenter);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(6);
    auto *title = ui::label(QStringLiteral("Multitonic"), "HeroTitle");
    title->setStyleSheet(QStringLiteral("background: transparent;"));
    auto *tagline = ui::label(tr("Votre boîte à outils multimédia : rangez, analysez et convertissez "
                                 "vos vidéos, au même endroit."), "HeroTagline");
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

    // ----- Outils -----
    v->addWidget(ui::label(tr("OUTILS"), "SidebarSection"));
    auto *grid = new QGridLayout;
    grid->setSpacing(18);
    int i = 0;
    for (const auto &tool : ToolRegistry::instance().tools()) {
        const QString id = tool->id();
        grid->addWidget(new ToolCard(*tool, [this, id] { emit toolActivated(id); }), i / 3, i % 3);
        ++i;
    }
    // Emplacement réservé aux prochains outils.
    auto *soon = new QFrame;
    soon->setObjectName(QStringLiteral("ComingSoonCard"));
    soon->setMinimumHeight(190);
    auto *sv = new QVBoxLayout(soon);
    sv->setContentsMargins(22, 22, 22, 20);
    auto *sparkle = new QLabel;
    sparkle->setPixmap(icons::pixmap("sparkles", theme::textMuted, 26));
    sv->addWidget(sparkle);
    sv->addWidget(ui::label(tr("Bientôt d'autres outils"), "ToolCardTitle"));
    auto *sd = ui::label(tr("Multitonic est modulaire : chaque nouvel outil vient se ranger ici."), "Muted");
    sd->setWordWrap(true);
    sv->addWidget(sd, 1);
    grid->addWidget(soon, i / 3, i % 3);
    for (int c = 0; c < 3; ++c)
        grid->setColumnStretch(c, 1);
    v->addLayout(grid);
    v->addStretch();

    scroll->setWidget(content);
    refreshStatus();
}

void HomePage::refreshStatus()
{
    if (ffmpeg::isAvailable())
        ui::setPillState(m_ffmpegPill, "ok", tr("●  FFmpeg prêt"));
    else
        ui::setPillState(m_ffmpegPill, "error", tr("●  FFmpeg introuvable — voir Paramètres"));
}

} // namespace mt
