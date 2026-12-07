#include "app/DesktopOnlyPage.h"

#include "core/Platform.h"
#include "core/Ui.h"

namespace mt {

QString DesktopOnlyPage::reasonFor(const QString &toolId)
{
    if (toolId == QLatin1String("library"))
        return tr("Le dépôt analyse vos vidéos avec FFmpeg et FFprobe, qui ne fonctionnent pas sur téléphone.");
    if (toolId == QLatin1String("converter") || toolId == QLatin1String("audioconv"))
        return tr("Les conversions sont faites par FFmpeg, un programme qui ne tourne que sur ordinateur.");
    if (toolId == QLatin1String("editor"))
        return tr("Le montage lit et exporte les vidéos avec FFmpeg et demande un grand écran.");
    if (toolId == QLatin1String("audio"))
        return tr("Le studio audio importe et exporte les sons avec FFmpeg.");
    if (toolId == QLatin1String("studio"))
        return tr("La capture d'écran, des caméras et la diffusion en direct passent par FFmpeg et Windows.");
    if (toolId == QLatin1String("downloader"))
        return tr("Le téléchargement utilise yt-dlp et FFmpeg, deux programmes pour ordinateur.");
    if (toolId == QLatin1String("removebg"))
        return tr("Le détourage utilise le moteur d'IA ONNX Runtime, livré seulement avec la version ordinateur.");
    return tr("Cet outil utilise des programmes qui ne fonctionnent que sur ordinateur.");
}

DesktopOnlyPage::DesktopOnlyPage(const Tool &tool, QWidget *parent) : ToolPage(parent)
{
    setObjectName(QStringLiteral("PageRoot"));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(24, 24, 24, 24);
    v->setSpacing(14);
    v->addStretch(1);

    const QColor c = tool.accentColor();
    auto *badge = new QLabel;
    badge->setFixedSize(72, 72);
    badge->setAlignment(Qt::AlignCenter);
    badge->setPixmap(icons::pixmap(tool.iconName(), c, 36));
    badge->setStyleSheet(QStringLiteral("background: rgba(%1,%2,%3,0.16); border-radius: 20px;")
                             .arg(c.red()).arg(c.green()).arg(c.blue()));
    v->addWidget(badge, 0, Qt::AlignHCenter);

    auto *title = ui::label(tool.name(), "PageTitle");
    title->setAlignment(Qt::AlignCenter);
    title->setWordWrap(true);
    v->addWidget(title);

    auto *pill = new QLabel;
    ui::setPillState(pill, "warn", QStringLiteral("💻  ") + platform::desktopOnlyMessage());
    v->addWidget(pill, 0, Qt::AlignHCenter);

    auto *why = ui::label(reasonFor(tool.id()), "Muted");
    why->setAlignment(Qt::AlignCenter);
    why->setWordWrap(true);
    v->addWidget(why);
    auto *how = ui::label(tr("Installez Multitonic sur votre PC Windows pour l'utiliser : vos réglages "
                             "et vos comptes TempTaff restent les mêmes."), "Muted");
    how->setAlignment(Qt::AlignCenter);
    how->setWordWrap(true);
    v->addWidget(how);

    auto *back = ui::button(tr("Retour à l'accueil"), QStringLiteral("home"), true);
    connect(back, &QPushButton::clicked, this, &DesktopOnlyPage::backRequested);
    v->addWidget(back, 0, Qt::AlignHCenter);
    v->addStretch(2);
}

} // namespace mt
