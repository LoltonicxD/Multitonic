#include "tools/library/MediaVault.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSettings>
#include <QStandardPaths>

namespace mt::vault {

QStringList videoExtensions()
{
    return {"mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "flv", "mpg", "mpeg", "m2v",
            "vob", "ts", "mts", "m2ts", "mxf", "3gp", "ogv", "dv", "f4v", "asf", "rm", "rmvb"};
}

QStringList imageExtensions()
{
    return {"jpg", "jpeg", "png", "webp", "gif", "bmp", "tif", "tiff", "tga", "heic", "heif", "avif", "jfif"};
}

QStringList audioExtensions()
{
    return {"mp3", "wav", "flac", "m4a", "aac", "ogg", "oga", "opus", "wma", "aif", "aiff", "alac", "ac3"};
}

QStringList mediaExtensions()
{
    return videoExtensions() + imageExtensions() + audioExtensions();
}

Kind kindOf(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (videoExtensions().contains(ext))
        return Kind::Video;
    if (imageExtensions().contains(ext))
        return Kind::Image;
    if (audioExtensions().contains(ext))
        return Kind::Audio;
    return Kind::Other;
}

bool isMediaFile(const QString &path)
{
    return kindOf(path) != Kind::Other;
}

QString folderFor(Kind kind)
{
    switch (kind) {
    case Kind::Video:
        return QStringLiteral("Vidéos");
    case Kind::Image:
        return QStringLiteral("Images");
    case Kind::Audio:
        return QStringLiteral("Audio");
    case Kind::Other:
        break;
    }
    return QStringLiteral("Autres");
}

QString directory()
{
    const QString custom = QSettings().value("library/vaultDir").toString();
    if (!custom.isEmpty())
        return custom;
    QString base = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (base.isEmpty())
        base = QDir::homePath();
    return QDir(base).filePath(QStringLiteral("Multitonic"));
}

void setDirectory(const QString &dir)
{
    QSettings st;
    st.setValue("library/vaultDir", QDir::fromNativeSeparators(dir));
    st.setValue("library/vaultChosen", true);
}

bool directoryChosen()
{
    QSettings st;
    return st.value("library/vaultChosen", false).toBool() || !st.value("library/vaultDir").toString().isEmpty();
}

static bool ignored(const QFileInfo &fi)
{
    const QString name = fi.fileName();
    return name.startsWith('.') || name.startsWith(QLatin1String("~$")) || name.endsWith(QLatin1String(".part"))
        || name.endsWith(QLatin1String(".tmp")) || name.endsWith(QLatin1String(".crdownload"));
}

QStringList scan(const QString &dir)
{
    QStringList out;
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        return out;
    QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (ignored(fi) || fi.absolutePath().contains(QLatin1String("/.")))
            continue;
        if (isMediaFile(fi.fileName()))
            out << fi.absoluteFilePath();
    }
    out.sort();
    return out;
}

QHash<QString, QStringList> indexByName(const QString &dir)
{
    QHash<QString, QStringList> index;
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        return index;
    QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (isMediaFile(fi.fileName()))
            index[fi.fileName().toLower()] << fi.absoluteFilePath();
    }
    return index;
}

QString copyIntoVault(const QString &src, const QString &vaultDir, QString *error)
{
    const QFileInfo fi(src);
    const QDir target(QDir(vaultDir).filePath(folderFor(kindOf(src))));
    if (!QDir().mkpath(target.absolutePath())) {
        if (error)
            *error = QObject::tr("Impossible de créer le dossier %1").arg(QDir::toNativeSeparators(target.absolutePath()));
        return {};
    }
    QString dst = target.filePath(fi.fileName());
    int n = 2;
    while (QFileInfo::exists(dst))
        dst = target.filePath(QStringLiteral("%1 (%2).%3").arg(fi.completeBaseName()).arg(n++).arg(fi.suffix()));
    // Copie sous un nom temporaire : le suivi du dossier ne voit jamais un fichier à moitié copié.
    const QString partial = dst + QStringLiteral(".part");
    QFile::remove(partial);
    if (!QFile::copy(src, partial) || !QFile::rename(partial, dst)) {
        QFile::remove(partial);
        if (error)
            *error = QObject::tr("Copie impossible de %1").arg(fi.fileName());
        return {};
    }
    return dst;
}

bool isInside(const QString &path, const QString &dir)
{
    if (dir.isEmpty())
        return false;
    // Même normalisation des deux côtés (sous Windows, QDir et QFileInfo n'ajoutent pas tous deux la lettre de lecteur).
    const QString root = QDir::cleanPath(QFileInfo(dir).absoluteFilePath()) + '/';
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).startsWith(root, Qt::CaseInsensitive);
}

} // namespace mt::vault
