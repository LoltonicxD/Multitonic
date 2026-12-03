#include "app/MainWindow.h"
#include "core/AppEvents.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "core/ToolRegistry.h"
#include "core/Updater.h"

#include <QApplication>
#include <QIcon>
#include <QPointer>
#include <QTimer>

namespace {

// Recrée la fenêtre principale pour appliquer une nouvelle apparence partout
// (les icônes et couleurs sont calculées à la construction des pages).
void rebuildWindow(QPointer<mt::MainWindow> &window, bool showSettings)
{
    if (window) {
        window->saveWindowState();
        window->hide();
        window->deleteLater();
    }
    mt::theme::apply(*qApp);
    window = new mt::MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    if (showSettings)
        window->showSettings();
    window->show();
}

} // namespace

int main(int argc, char *argv[])
{
    // Les ressources (logo, icônes) sont compilées dans la bibliothèque statique.
    Q_INIT_RESOURCE(resources);

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Multitonic"));
    QApplication::setApplicationName(QStringLiteral("Multitonic"));
    QApplication::setApplicationDisplayName(QStringLiteral("Multitonic"));
    QApplication::setApplicationVersion(QStringLiteral(MULTITONIC_VERSION));

    QIcon appIcon;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
        appIcon.addPixmap(mt::icons::logo(size));
    QApplication::setWindowIcon(appIcon);

    mt::ToolRegistry::registerBuiltinTools();

    QPointer<mt::MainWindow> window;
    rebuildWindow(window, false);

    // Changement d'apparence : appliqué tout de suite, ou à la fin des conversions en cours.
    auto *events = mt::AppEvents::instance();
    bool pending = false;
    QObject::connect(events, &mt::AppEvents::appearanceChanged, &app, [&] {
        if (events->isConversionRunning()) {
            pending = true;
            emit events->statusMessage(QObject::tr("La nouvelle apparence sera appliquée à la fin des conversions."));
            return;
        }
        QTimer::singleShot(0, &app, [&] { rebuildWindow(window, true); });
    });
    QObject::connect(events, &mt::AppEvents::conversionRunningChanged, &app, [&](bool running) {
        if (!running && pending) {
            pending = false;
            QTimer::singleShot(0, &app, [&] { rebuildWindow(window, false); });
        }
    });

    // « Ouvrir avec Multitonic » : les fichiers passés en argument vont au dépôt.
    const QStringList files = QApplication::arguments().mid(1);
    if (!files.isEmpty())
        emit events->openToolRequested(QStringLiteral("library"), files);

    // Recherche discrète de mise à jour quelques secondes après le démarrage.
    if (mt::Updater::instance()->autoCheck())
        QTimer::singleShot(4000, &app, [] { mt::Updater::instance()->check(true); });

    return app.exec();
}
