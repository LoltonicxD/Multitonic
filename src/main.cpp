#include "app/MainWindow.h"
#include "core/AppEvents.h"
#include "core/Icons.h"
#include "core/Theme.h"
#include "core/ToolRegistry.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    // Les ressources (logo, icônes) sont compilées dans la bibliothèque statique.
    Q_INIT_RESOURCE(resources);

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Multitonic"));
    QApplication::setApplicationName(QStringLiteral("Multitonic"));
    QApplication::setApplicationDisplayName(QStringLiteral("Multitonic"));
    QApplication::setApplicationVersion(QStringLiteral(MULTITONIC_VERSION));

    mt::theme::apply(app);

    QIcon appIcon;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
        appIcon.addPixmap(mt::icons::logo(size));
    QApplication::setWindowIcon(appIcon);

    mt::ToolRegistry::registerBuiltinTools();

    mt::MainWindow window;
    window.show();

    // « Ouvrir avec Multitonic » : les fichiers passés en argument vont au dépôt.
    QStringList files = QApplication::arguments().mid(1);
    if (!files.isEmpty())
        emit mt::AppEvents::instance()->openToolRequested(QStringLiteral("library"), files);

    return app.exec();
}
