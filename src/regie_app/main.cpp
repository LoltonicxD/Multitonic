// Application « Régie Chauny » autonome : stock de gélatines LEE et planning de saison de la salle
// de Chauny (même base de données que le site et que l'outil de Multitonic), avec son installeur,
// son APK Android et son bouton « Mise à jour ».
#include "core/AppEvents.h"
#include "core/Theme.h"
#include "core/Updater.h"
#include "regie_app/RegieWindow.h"

#include <QApplication>
#include <QIcon>
#include <QPointer>
#include <QTimer>

namespace {

void rebuildWindow(QPointer<mt::RegieWindow> &window)
{
    if (window) {
        window->saveWindowState();
        window->hide();
        window->deleteLater();
    }
    mt::theme::apply(*qApp);
    window = new mt::RegieWindow;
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
    QApplication::setApplicationName(QStringLiteral("RegieChauny"));
    QApplication::setApplicationDisplayName(QStringLiteral("Régie Chauny"));
    QApplication::setApplicationVersion(QStringLiteral(MULTITONIC_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/web/regie-chauny/chauny.png")));

    // Le bouton « Mise à jour » cherche RegieChauny-Setup.exe / RegieChauny-Android.apk dans les releases.
    mt::Updater::setProduct(QStringLiteral("RegieChauny"));
    mt::regieapp::importFromMultitonic();

    QPointer<mt::RegieWindow> window;
    rebuildWindow(window);

    QObject::connect(mt::AppEvents::instance(), &mt::AppEvents::appearanceChanged, &app,
                     [&] { QTimer::singleShot(0, &app, [&] { rebuildWindow(window); }); });

    // Recherche discrète de mise à jour quelques secondes après le démarrage.
    if (mt::Updater::instance()->autoCheck())
        QTimer::singleShot(4000, &app, [] { mt::Updater::instance()->check(true); });

    return app.exec();
}
