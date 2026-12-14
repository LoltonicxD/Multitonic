#include "app/UpdateButton.h"

#include "core/Platform.h"
#include "core/Theme.h"
#include "core/Ui.h"
#include "core/Updater.h"

#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>

namespace mt {

namespace {

// Le style « Pill » (texte gras, marges intérieures) n'est pas compté tant que l'étiquette
// n'a jamais été affichée : on réserve la largeur nécessaire pour ne pas couper le texte.
void fitPill(QLabel *pill)
{
    QFont f = pill->font();
    f.setBold(true);
    pill->setMinimumWidth(QFontMetrics(f).horizontalAdvance(pill->text()) + 32);
    pill->updateGeometry();
}

QString formatSize(qint64 bytes)
{
    return QStringLiteral("%1 Mo").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
}

// Début des notes de version (patch note) de la release, en texte brut et court.
QString notesExcerpt(const QString &markdown)
{
    QStringList lines;
    for (QString line : markdown.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("**Full Changelog")))
            continue;
        while (line.startsWith(QLatin1Char('#')))
            line.remove(0, 1);
        line.replace(QStringLiteral("**"), QString());
        if (line.startsWith(QLatin1String("* ")) || line.startsWith(QLatin1String("- ")))
            line = QStringLiteral("• ") + line.mid(2);
        lines << line.trimmed();
        if (lines.size() >= 8) {
            lines << QStringLiteral("…");
            break;
        }
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

UpdateButton::UpdateButton(const QString &appName, QWidget *window)
    : QObject(window)
    , m_appName(appName)
    , m_window(window)
{
    m_status = new QLabel;
    m_status->setVisible(false);
    m_button = ui::button(tr("Mise à jour"), QStringLiteral("refresh"));
    m_button->setToolTip(tr("Rechercher et installer la dernière version de %1").arg(appName));
    connect(m_button, &QPushButton::clicked, this, &UpdateButton::onClicked);

    Updater *up = Updater::instance();
    connect(up, &Updater::checkStarted, this, [this] { refresh(); });
    connect(up, &Updater::checkFinished, this, [this](bool available, const QString &error, bool silent) {
        const bool install = m_installAfterCheck && available;
        m_installAfterCheck = false;
        refresh(silent ? QString() : error, !silent);
        if (install)
            onClicked();
    });
    connect(up, &Updater::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_button->setText(total > 0 ? tr("Téléchargement… %1 %").arg(int(received * 100 / total))
                                    : tr("Téléchargement… %1").arg(formatSize(received)));
    });
    connect(up, &Updater::downloadFinished, this, [this](bool ok, const QString &error) {
        if (!ok) {
            refresh(error);
            return;
        }
        refresh();
        if (Updater::instance()->canInstallAutomatically()) {
            ui::setPillState(m_status, "ok", tr("Installation de la mise à jour…"));
            m_status->setVisible(true);
            fitPill(m_status);
        }
    });
    refresh();
}

void UpdateButton::onClicked()
{
    Updater *up = Updater::instance();
    if (up->isDownloading()) {
        if (QMessageBox::question(m_window, tr("Mise à jour"), tr("Annuler le téléchargement de la mise à jour ?"))
            == QMessageBox::Yes)
            up->cancelDownload();
        return;
    }
    if (up->isChecking())
        return;
    if (!up->updateAvailable()) {
        // Un clic = vérifier, puis proposer l'installation si une version plus récente existe.
        m_installAfterCheck = true;
        up->check(false);
        return;
    }
    const Updater::Release r = up->latest();
    QString text = tr("La version %1 de %2 est disponible (vous avez la %3).")
                       .arg(r.version, m_appName, Updater::currentVersion());
    const QString notes = notesExcerpt(r.notes);
    if (!notes.isEmpty())
        text += QStringLiteral("\n\n") + tr("Nouveautés :") + QLatin1Char('\n') + notes;
    text += QStringLiteral("\n\n");
    if (up->canInstallAutomatically())
        text += tr("Elle va être téléchargée (%1) puis installée ; %2 redémarrera tout seul.")
                    .arg(r.installerSize > 0 ? formatSize(r.installerSize) : tr("quelques Mo"), m_appName);
    else if (platform::isMobile())
        text += tr("Le fichier d'installation (APK) va s'ouvrir dans le navigateur ; Android proposera ensuite "
                   "de mettre l'application à jour.");
    else
        text += tr("La page de téléchargement va s'ouvrir dans le navigateur.");
    if (QMessageBox::question(m_window, tr("Mettre à jour %1").arg(m_appName), text) != QMessageBox::Yes)
        return;
    up->downloadAndInstall();
    refresh();
}

void UpdateButton::refresh(const QString &error, bool justChecked)
{
    Updater *up = Updater::instance();
    const auto setPrimary = [this](bool primary) {
        m_button->setProperty("primary", primary);
        m_button->setIcon(icons::icon(QStringLiteral("refresh"), primary ? QColor(Qt::white) : theme::text));
        m_button->style()->unpolish(m_button);
        m_button->style()->polish(m_button);
    };
    const auto showStatus = [this](const char *state, const QString &text) {
        ui::setPillState(m_status, state, text);
        m_status->setVisible(true);
        fitPill(m_status);
    };
    m_button->setEnabled(true);
    if (up->isDownloading()) {
        setPrimary(true);
        m_button->setText(tr("Téléchargement…"));
        return;
    }
    if (up->isChecking()) {
        setPrimary(false);
        m_button->setEnabled(false);
        m_button->setText(tr("Recherche…"));
        return;
    }
    if (up->updateAvailable()) {
        setPrimary(true);
        m_button->setText(tr("Installer la %1").arg(up->latest().version));
        showStatus("warn", tr("●  Nouvelle version disponible"));
        return;
    }
    setPrimary(false);
    m_button->setText(tr("Mise à jour"));
    if (!error.isEmpty()) {
        showStatus("error", error);
        m_status->setToolTip(error);
    } else if (justChecked) {
        showStatus("ok", tr("✓  %1 est à jour").arg(m_appName));
    } else {
        m_status->setVisible(false);
    }
}

} // namespace mt
