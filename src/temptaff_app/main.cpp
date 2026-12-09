// Application TempTaff autonome : le suivi d'heures de Multitonic dans sa propre fenêtre,
// avec son installeur, son APK Android et son bouton « Mise à jour ».
#include "core/AppEvents.h"
#include "core/Theme.h"
#include "core/Updater.h"
#include "temptaff_app/TempTaffWindow.h"

#include <QApplication>
#include <QIcon>
#include <QPointer>
#include <QTimer>

namespace {

void rebuildWindow(QPointer<mt::TempTaffWindow> &window)
{
    if (window) {
        window->saveWindowState();
        window->hide();
        window->deleteLater();
    }
    mt::theme::apply(*qApp);
    window = new mt::TempTaffWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
}

} // namespace

int main(int argc, char *argv[])
{
    // Icônes communes (compilées dans la bibliothèque statique).
    Q_INIT_RESOURCE(resources);

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Multitonic"));
    QApplication::setApplicationName(QStringLiteral("TempTaff"));
    QApplication::setApplicationDisplayName(QStringLiteral("TempTaff"));
    QApplication::setApplicationVersion(QStringLiteral(MULTITONIC_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/temptaff_app/logo.svg")));

    // Le bouton « Mise à jour » cherche TempTaff-Setup.exe / TempTaff-Android.apk dans les releases.
    mt::Updater::setProduct(QStringLiteral("TempTaff"));
    mt::temptaffapp::importFromMultitonic();

    QPointer<mt::TempTaffWindow> window;
    rebuildWindow(window);

    QObject::connect(mt::AppEvents::instance(), &mt::AppEvents::appearanceChanged, &app,
                     [&] { QTimer::singleShot(0, &app, [&] { rebuildWindow(window); }); });

    // Recherche discrète de mise à jour quelques secondes après le démarrage.
    if (mt::Updater::instance()->autoCheck())
        QTimer::singleShot(4000, &app, [] { mt::Updater::instance()->check(true); });

    return app.exec();
}
