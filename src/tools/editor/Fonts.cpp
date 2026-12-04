#include "tools/editor/Fonts.h"

#include <QDir>
#include <QFontDatabase>
#include <QHash>
#include <QObject>
#include <QStringList>

// Q_INIT_RESOURCE doit être appelé hors de tout espace de noms.
static void initEditorFontResources()
{
    Q_INIT_RESOURCE(editor_fonts);
}

namespace mt::editor::fonts {

namespace {

struct Known
{
    const char *family;
    int category; // 0 titres, 1 modernes, 2 manuscrites, 3 fantaisie, 4 rétro
};

// Ordre et classement d'affichage des familles intégrées.
const Known kKnown[] = {
    {"Bebas Neue", 0},   {"Anton", 0},           {"Oswald", 0},          {"Archivo Black", 0},
    {"Staatliches", 0},  {"Luckiest Guy", 0},    {"Bangers", 0},         {"Abril Fatface", 0},
    {"Poppins", 1},      {"Montserrat", 1},      {"Fredoka", 1},         {"Righteous", 1},
    {"Playfair Display", 1}, {"Cinzel", 1},
    {"Pacifico", 2},     {"Lobster", 2},         {"Dancing Script", 2},  {"Great Vibes", 2},
    {"Satisfy", 2},      {"Caveat", 2},          {"Permanent Marker", 2},
    {"Bungee", 3},       {"Black Ops One", 3},   {"Creepster", 3},       {"Orbitron", 3},
    {"Audiowide", 3},
    {"Monoton", 4},      {"Press Start 2P", 4},
};

QString categoryName(int c)
{
    switch (c) {
    case 0: return QObject::tr("Titres percutants");
    case 1: return QObject::tr("Modernes et élégantes");
    case 2: return QObject::tr("Manuscrites");
    case 3: return QObject::tr("Fantaisie");
    default: return QObject::tr("Rétro");
    }
}

QVector<FontChoice> &list()
{
    static QVector<FontChoice> l;
    return l;
}

} // namespace

void ensureLoaded()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    initEditorFontResources();
    QStringList families;
    const QDir dir(QStringLiteral(":/editor-fonts"));
    for (const QString &file : dir.entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files)) {
        const int id = QFontDatabase::addApplicationFont(dir.filePath(file));
        if (id >= 0)
            families << QFontDatabase::applicationFontFamilies(id);
    }
    families.removeDuplicates();
    QVector<FontChoice> &out = list();
    for (const Known &k : kKnown) {
        const QString f = QString::fromLatin1(k.family);
        if (families.contains(f)) {
            out.append({f, categoryName(k.category)});
            families.removeAll(f);
        }
    }
    // Familles au nom inattendu (selon le système) : ajoutées à la fin.
    for (const QString &f : families)
        out.append({f, categoryName(3)});
}

const QVector<FontChoice> &bundled()
{
    ensureLoaded();
    return list();
}

bool isBundled(const QString &family)
{
    for (const FontChoice &c : bundled())
        if (c.family == family)
            return true;
    return false;
}

} // namespace mt::editor::fonts
