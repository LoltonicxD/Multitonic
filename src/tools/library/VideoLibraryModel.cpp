#include "tools/library/VideoLibraryModel.h"

#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/ProcessPool.h"
#include "tools/library/MediaVault.h"

#include <QDir>
#include <QSet>
#include <algorithm>
#include <functional>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

namespace mt {

namespace {
// Clé de comparaison d'un chemin (insensible à la casse sous Windows).
QString pathKey(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
#ifdef Q_OS_WIN
    return abs.toLower();
#else
    return abs;
#endif
}
} // namespace

// ---------------------------------------------------------------------------
// VideoItem
// ---------------------------------------------------------------------------

QJsonObject VideoItem::toJson() const
{
    return QJsonObject{
        {"id", id},
        {"path", path},
        {"title", title},
        {"tags", QJsonArray::fromStringList(tags)},
        {"favorite", favorite},
        {"addedAt", addedAt.toString(Qt::ISODate)},
        {"probed", probed},
        {"info", info.toJson()},
        {"imageW", imageSize.width()},
        {"imageH", imageSize.height()},
        {"youtubeId", youtubeId},
        {"youtubeAt", youtubeAt.toString(Qt::ISODate)},
    };
}

int VideoItem::kind() const
{
    return int(vault::kindOf(path));
}

VideoItem VideoItem::fromJson(const QJsonObject &o)
{
    VideoItem v;
    v.id = o.value("id").toString();
    v.path = o.value("path").toString();
    v.title = o.value("title").toString();
    for (const QJsonValue &t : o.value("tags").toArray())
        v.tags << t.toString();
    v.favorite = o.value("favorite").toBool();
    v.addedAt = QDateTime::fromString(o.value("addedAt").toString(), Qt::ISODate);
    v.probed = o.value("probed").toBool();
    v.info = MediaInfo::fromJson(o.value("info").toObject());
    v.imageSize = QSize(o.value("imageW").toInt(-1), o.value("imageH").toInt(-1));
    v.youtubeId = o.value("youtubeId").toString();
    v.youtubeAt = QDateTime::fromString(o.value("youtubeAt").toString(), Qt::ISODate);
    return v;
}

// ---------------------------------------------------------------------------
// VideoLibraryModel
// ---------------------------------------------------------------------------

VideoLibraryModel::VideoLibraryModel(const QString &storageDir, QObject *parent)
    : QAbstractListModel(parent), m_pool(new ProcessPool(2, this))
{
    m_dir = storageDir.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : storageDir;
    QDir().mkpath(QDir(m_dir).filePath(QStringLiteral("thumbnails")));

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, &VideoLibraryModel::save);
    connect(m_pool, &ProcessPool::busyChanged, this, [this](bool b) { setBusy(b); });

    // Le dossier du dépôt est surveillé : un fichier qu'on y dépose apparaît dans Multitonic.
    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(900);
    connect(&m_syncTimer, &QTimer::timeout, this, &VideoLibraryModel::syncVault);
}

VideoLibraryModel::~VideoLibraryModel()
{
    if (m_saveTimer.isActive())
        save();
}

int VideoLibraryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant VideoLibraryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const VideoItem &v = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return v.title;
    case Qt::ToolTipRole:
        return QDir::toNativeSeparators(v.path);
    case IdRole:
        return v.id;
    case PathRole:
        return v.path;
    case TagsRole:
        return v.tags;
    case FavoriteRole:
        return v.favorite;
    case AddedRole:
        return v.addedAt;
    case DurationRole:
        return v.info.duration;
    case SizeRole:
        return v.info.size;
    case MissingRole:
        return v.missing;
    case ThumbnailRole: {
        auto it = m_thumbs.find(v.id);
        if (it == m_thumbs.end()) {
            QPixmap pm;
            const QString p = thumbnailPath(v.id);
            if (QFileInfo::exists(p))
                pm.load(p);
            it = m_thumbs.insert(v.id, pm);
        }
        return it.value();
    }
    case KindRole:
        return v.kind();
    case YouTubeRole:
        return v.youtubeId;
    case SubtitleRole: {
        if (v.missing)
            return tr("Fichier introuvable");
        if (!v.probed)
            return tr("Analyse…");
        QStringList parts;
        if (v.kind() == int(vault::Kind::Image)) {
            if (v.imageSize.isValid())
                parts << QStringLiteral("%1 × %2").arg(v.imageSize.width()).arg(v.imageSize.height());
            parts << QFileInfo(v.path).suffix().toUpper() << fmt::size(v.info.size);
            parts.removeAll(QString());
            return parts.join(QStringLiteral(" · "));
        }
        if (v.kind() == int(vault::Kind::Audio))
            parts << prettyCodecName(v.info.audioCodec);
        if (v.info.hasVideo)
            parts << v.info.scanLabel() << prettyCodecName(v.info.videoCodec);
        parts << fmt::size(v.info.size);
        parts.removeAll(QString());
        return parts.join(QStringLiteral(" · "));
    }
    case BadgeRole:
        if (v.kind() == int(vault::Kind::Image))
            return QString();
        return v.info.duration > 0 ? fmt::duration(v.info.duration) : QString();
    case SearchTextRole:
        return QStringList{v.title, QFileInfo(v.path).fileName(), v.tags.join(' '),
                           v.info.scanLabel(), prettyCodecName(v.info.videoCodec),
                           v.info.videoCodec, prettyCodecName(v.info.audioCodec),
                           v.kind() == int(vault::Kind::Image) ? tr("image photo")
                           : v.kind() == int(vault::Kind::Audio) ? tr("audio son musique")
                                                                  : tr("vidéo"),
                           v.youtubeId.isEmpty() ? QString() : QStringLiteral("youtube")}
            .join(' ');
    }
    return {};
}

QHash<int, QByteArray> VideoLibraryModel::roleNames() const
{
    return {{IdRole, "id"}, {PathRole, "path"}, {TitleRole, "title"}, {TagsRole, "tags"},
            {FavoriteRole, "favorite"}, {DurationRole, "duration"}};
}

int VideoLibraryModel::rowOf(const QString &id) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items.at(i).id == id)
            return i;
    return -1;
}

QString VideoLibraryModel::vaultDirectory() const
{
    return vault::directory();
}

void VideoLibraryModel::setVaultDirectory(const QString &dir)
{
    vault::setDirectory(dir);
    if (m_watcher)
        updateWatchedDirs();
    syncVault();
}

bool VideoLibraryModel::isInVault(const QString &path) const
{
    return vault::isInside(path, vaultDirectory());
}

QStringList VideoLibraryModel::videoExtensions()
{
    return vault::videoExtensions();
}

QStringList VideoLibraryModel::collectMedia(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir())
            out << vault::scan(p);
        else if (fi.isFile() && vault::isMediaFile(p))
            out << fi.absoluteFilePath();
    }
    out.removeDuplicates();
    return out;
}

bool VideoLibraryModel::isVideoFile(const QString &path)
{
    return videoExtensions().contains(QFileInfo(path).suffix().toLower());
}

QStringList VideoLibraryModel::collectVideos(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString f = it.next();
                if (isVideoFile(f))
                    out << QFileInfo(f).absoluteFilePath();
            }
        } else if (fi.isFile() && isVideoFile(p)) {
            out << fi.absoluteFilePath();
        }
    }
    out.removeDuplicates();
    return out;
}

int VideoLibraryModel::importFiles(const QStringList &paths, bool copyToVault)
{
    QSet<QString> known;
    for (const VideoItem &v : m_items)
        known.insert(QFileInfo(v.path).absoluteFilePath());
    QStringList fresh;
    for (const QString &f : collectMedia(paths)) {
        m_ignored.remove(pathKey(f));
        if (!known.contains(f))
            fresh << f;
    }
    if (fresh.isEmpty()) {
        emit importFinished(0);
        return 0;
    }

    // Fichiers déjà dans le dossier du dépôt : inutile de les copier une seconde fois.
    const QString vaultDir = vaultDirectory();
    QStringList toCopy;
    QStringList direct;
    for (const QString &f : fresh)
        (copyToVault && !vault::isInside(f, vaultDir) ? toCopy : direct) << f;
    addPaths(direct);
    if (toCopy.isEmpty()) {
        if (!direct.isEmpty())
            emit mediaImported(direct);
        emit importFinished(int(direct.size()));
        return int(direct.size());
    }

    // Copie en arrière-plan : les vidéos peuvent peser plusieurs Go.
    setBusy(true);
    m_copying = true;
    const int already = int(direct.size());
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher, already, direct] {
        const QStringList copied = watcher->result();
        watcher->deleteLater();
        m_copying = false;
        setBusy(false);
        addPaths(copied);
        if (!direct.isEmpty() || !copied.isEmpty())
            emit mediaImported(direct + copied);
        emit importFinished(already + int(copied.size()));
        if (m_watcher)
            updateWatchedDirs();
        if (m_syncPending)
            m_syncTimer.start();
    });
    watcher->setFuture(QtConcurrent::run([toCopy, vaultDir]() {
        QStringList copied;
        for (const QString &src : toCopy) {
            const QString dst = vault::copyIntoVault(src, vaultDir);
            if (!dst.isEmpty())
                copied << dst;
        }
        return copied;
    }));
    return int(fresh.size());
}

void VideoLibraryModel::addPaths(QStringList paths)
{
    // Jamais deux fois le même fichier (import et suivi du dossier peuvent se croiser).
    QSet<QString> known;
    for (const VideoItem &v : m_items)
        known.insert(pathKey(v.path));
    QStringList unique;
    for (const QString &p : paths) {
        const QString key = pathKey(p);
        if (!known.contains(key)) {
            known.insert(key);
            unique << p;
        }
    }
    paths = unique;
    if (paths.isEmpty())
        return;
    const int first = int(m_items.size());
    beginInsertRows({}, first, first + int(paths.size()) - 1);
    QStringList ids;
    for (const QString &p : paths) {
        VideoItem v;
        v.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        v.path = p;
        v.title = QFileInfo(p).completeBaseName();
        v.addedAt = QDateTime::currentDateTime();
        v.info.size = QFileInfo(p).size();
        m_items.append(v);
        ids << v.id;
    }
    endInsertRows();
    for (const QString &id : ids)
        analyze(id);
    scheduleSave();
}

void VideoLibraryModel::analyzeImage(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const QString path = m_items.at(row).path;
    const QString thumb = thumbnailPath(id);
    setBusy(true);
    auto *watcher = new QFutureWatcher<QSize>(this);
    connect(watcher, &QFutureWatcher<QSize>::finished, this, [this, watcher, id] {
        const QSize size = watcher->result();
        watcher->deleteLater();
        setBusy(false);
        const int r = rowOf(id);
        if (r < 0)
            return;
        VideoItem &v = m_items[r];
        v.probed = true;
        v.imageSize = size;
        v.info.size = QFileInfo(v.path).size();
        m_thumbs.remove(id);
        emit dataChanged(index(r), index(r));
        scheduleSave();
    });
    watcher->setFuture(QtConcurrent::run([path, thumb] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QSize size = reader.size();
        if (size.isValid() && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
            size.transpose();
        // Miniature réduite à la lecture : rapide même pour une photo de 50 Mpx.
        const QSize raw = reader.size();
        if (raw.isValid() && (raw.width() > 640 || raw.height() > 640))
            reader.setScaledSize(raw.scaled(640, 640, Qt::KeepAspectRatio));
        QImage img = reader.read();
        if (!img.isNull()) {
            if (!size.isValid())
                size = img.size();
            if (img.hasAlphaChannel()) {
                QImage flat(img.size(), QImage::Format_RGB32);
                flat.fill(QColor(0x22, 0x26, 0x33));
                QPainter p(&flat);
                p.drawImage(0, 0, img);
                p.end();
                img = flat;
            }
            img.save(thumb, "JPG", 85);
        }
        return size;
    }));
}

void VideoLibraryModel::analyze(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    if (m_items.at(row).kind() == int(vault::Kind::Image)) {
        analyzeImage(id);
        return;
    }
    const QString path = m_items.at(row).path;
    m_pool->run(ffmpeg::ffprobePath(), ffmpeg::probeArguments(path),
                [this, id](int code, const QByteArray &out, const QByteArray &) {
        const int r = rowOf(id);
        if (r < 0)
            return;
        VideoItem &v = m_items[r];
        v.probed = true;
        if (code == 0) {
            const qint64 size = QFileInfo(v.path).size();
            v.info = MediaInfo::fromProbeJson(out);
            if (v.info.size <= 0)
                v.info.size = size;
        }
        emit dataChanged(index(r), index(r));
        scheduleSave();
        if (v.info.hasVideo)
            generateThumbnail(id);
    });
}

void VideoLibraryModel::generateThumbnail(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const VideoItem &v = m_items.at(row);
    // Une image prise à ~15 % de la vidéo est souvent plus parlante que la toute première.
    const double at = v.info.duration > 0 ? qMin(v.info.duration * 0.15, 60.0) : 0;
    const QString out = thumbnailPath(id);
    const QString input = v.path;
    m_pool->run(ffmpeg::ffmpegPath(), ffmpeg::thumbnailArguments(input, out, at),
                [this, id, out, input, at](int, const QByteArray &, const QByteArray &) {
        if (!QFileInfo::exists(out) && at > 0) {
            // Certains fichiers ne permettent pas de se positionner : on réessaie au début.
            m_pool->run(ffmpeg::ffmpegPath(), ffmpeg::thumbnailArguments(input, out, 0),
                        [this, id](int, const QByteArray &, const QByteArray &) {
                m_thumbs.remove(id);
                const int r = rowOf(id);
                if (r >= 0)
                    emit dataChanged(index(r), index(r));
            });
            return;
        }
        m_thumbs.remove(id);
        const int r = rowOf(id);
        if (r >= 0)
            emit dataChanged(index(r), index(r));
    });
}

QString VideoLibraryModel::thumbnailPath(const QString &id) const
{
    return QDir(m_dir).filePath(QStringLiteral("thumbnails/%1.jpg").arg(id));
}

void VideoLibraryModel::removeRows(QList<int> rows, bool deleteVaultFiles)
{
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    for (int r : rows) {
        if (r < 0 || r >= m_items.size())
            continue;
        const VideoItem v = m_items.at(r);
        beginRemoveRows({}, r, r);
        m_items.removeAt(r);
        endRemoveRows();
        QFile::remove(thumbnailPath(v.id));
        m_thumbs.remove(v.id);
        if (deleteVaultFiles && isInVault(v.path))
            QFile::remove(v.path);
        else if (isInVault(v.path) && QFileInfo::exists(v.path))
            m_ignored.insert(pathKey(v.path));
    }
    scheduleSave();
}

void VideoLibraryModel::setTitle(int row, const QString &title)
{
    if (row < 0 || row >= m_items.size() || title.trimmed().isEmpty())
        return;
    m_items[row].title = title.trimmed();
    emit dataChanged(index(row), index(row));
    scheduleSave();
}

void VideoLibraryModel::setTags(int row, const QStringList &tags)
{
    if (row < 0 || row >= m_items.size())
        return;
    QStringList clean;
    for (const QString &t : tags) {
        const QString s = t.trimmed();
        if (!s.isEmpty() && !clean.contains(s, Qt::CaseInsensitive))
            clean << s;
    }
    m_items[row].tags = clean;
    emit dataChanged(index(row), index(row));
    scheduleSave();
}

void VideoLibraryModel::setFavorite(int row, bool favorite)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_items[row].favorite = favorite;
    emit dataChanged(index(row), index(row));
    scheduleSave();
}

void VideoLibraryModel::refreshMetadata()
{
    for (int i = 0; i < m_items.size(); ++i) {
        VideoItem &v = m_items[i];
        v.missing = !QFileInfo::exists(v.path);
        if (!v.missing && (!v.probed || (!v.info.valid && v.kind() != int(vault::Kind::Image))
                           || !QFileInfo::exists(thumbnailPath(v.id))))
            analyze(v.id);
    }
    if (!m_items.isEmpty())
        emit dataChanged(index(0), index(int(m_items.size()) - 1));
}

QStringList VideoLibraryModel::allTags() const
{
    QStringList tags;
    for (const VideoItem &v : m_items)
        for (const QString &t : v.tags)
            if (!tags.contains(t, Qt::CaseInsensitive))
                tags << t;
    tags.sort(Qt::CaseInsensitive);
    return tags;
}

void VideoLibraryModel::load()
{
    QFile f(QDir(m_dir).filePath(QStringLiteral("library.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonArray arr = root.value("videos").toArray();
    m_ignored.clear();
    for (const QJsonValue &v : root.value("ignored").toArray())
        m_ignored.insert(v.toString());
    beginResetModel();
    m_items.clear();
    m_thumbs.clear();
    for (const QJsonValue &v : arr) {
        VideoItem item = VideoItem::fromJson(v.toObject());
        if (item.id.isEmpty() || item.path.isEmpty())
            continue;
        item.missing = !QFileInfo::exists(item.path);
        m_items.append(item);
    }
    endResetModel();
    // Complète ce qui manque (ex. bibliothèque créée sans FFmpeg).
    for (const VideoItem &v : m_items)
        if (!v.missing && (!v.probed || ((v.info.hasVideo || v.kind() == int(vault::Kind::Image))
                                         && !QFileInfo::exists(thumbnailPath(v.id)))))
            analyze(v.id);
}

void VideoLibraryModel::setWatchVault(bool on)
{
    if (on && !m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_syncTimer.start(); });
        updateWatchedDirs();
    } else if (!on && m_watcher) {
        delete m_watcher;
        m_watcher = nullptr;
    }
}

void VideoLibraryModel::updateWatchedDirs()
{
    if (!m_watcher)
        return;
    const QStringList old = m_watcher->directories();
    if (!old.isEmpty())
        m_watcher->removePaths(old);
    const QString root = vaultDirectory();
    if (!QFileInfo(root).isDir())
        return;
    QStringList dirs{root};
    QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && dirs.size() < 400) {
        const QString d = it.next();
        if (!it.fileName().startsWith('.'))
            dirs << d;
    }
    m_watcher->addPaths(dirs);
}

void VideoLibraryModel::syncVault()
{
    // Pendant une copie, on attend la fin pour ne pas voir des fichiers incomplets.
    if (m_copying || m_scanning) {
        m_syncPending = true;
        return;
    }
    m_syncPending = false;
    m_scanning = true;
    const QString root = vaultDirectory();
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
        QStringList found;
        for (const QString &f : watcher->result())
            if (!m_ignored.contains(pathKey(f)))
                found << f;
        watcher->deleteLater();
        m_scanning = false;
        // État « introuvable » à jour (fichiers supprimés ou revenus).
        bool changed = false;
        for (VideoItem &v : m_items) {
            const bool missing = !QFileInfo::exists(v.path);
            if (missing != v.missing) {
                v.missing = missing;
                changed = true;
                if (!missing && !v.probed)
                    analyze(v.id);
            }
        }
        if (changed && !m_items.isEmpty())
            emit dataChanged(index(0), index(int(m_items.size()) - 1));
        const int before = int(m_items.size());
        addPaths(found);
        const int added = int(m_items.size()) - before;
        if (m_watcher)
            updateWatchedDirs();
        emit vaultSynced(added);
        if (m_syncPending)
            m_syncTimer.start();
    });
    watcher->setFuture(QtConcurrent::run([root] { return vault::scan(root); }));
}

int VideoLibraryModel::relinkMissing(const QString &searchDir)
{
    const QHash<QString, QStringList> index = vault::indexByName(searchDir);
    int found = 0;
    for (int r = 0; r < m_items.size(); ++r) {
        const VideoItem &v = m_items.at(r);
        if (!v.missing)
            continue;
        const QStringList candidates = index.value(QFileInfo(v.path).fileName().toLower());
        // Même nom ; si plusieurs, on préfère celui qui a la même taille.
        QString best;
        for (const QString &c : candidates)
            if (best.isEmpty() || (v.info.size > 0 && QFileInfo(c).size() == v.info.size))
                best = c;
        if (!best.isEmpty() && relink(r, best))
            ++found;
    }
    return found;
}

bool VideoLibraryModel::relink(int row, const QString &newPath)
{
    if (row < 0 || row >= m_items.size() || !QFileInfo::exists(newPath))
        return false;
    const QString abs = QFileInfo(newPath).absoluteFilePath();
    for (int i = 0; i < m_items.size(); ++i)
        if (i != row && QFileInfo(m_items.at(i).path).absoluteFilePath().compare(abs, Qt::CaseInsensitive) == 0)
            return false; // déjà présent dans le dépôt
    VideoItem &v = m_items[row];
    v.path = abs;
    v.missing = false;
    emit dataChanged(index(row), index(row));
    if (!v.probed || !QFileInfo::exists(thumbnailPath(v.id)))
        analyze(v.id);
    scheduleSave();
    return true;
}

int VideoLibraryModel::removeMissing()
{
    QList<int> rows;
    for (int r = 0; r < m_items.size(); ++r)
        if (m_items.at(r).missing)
            rows << r;
    removeRows(rows, false);
    return int(rows.size());
}

int VideoLibraryModel::missingCount() const
{
    int n = 0;
    for (const VideoItem &v : m_items)
        n += v.missing ? 1 : 0;
    return n;
}

void VideoLibraryModel::setPublished(int row, const QString &youtubeId)
{
    if (row < 0 || row >= m_items.size())
        return;
    m_items[row].youtubeId = youtubeId;
    m_items[row].youtubeAt = QDateTime::currentDateTime();
    emit dataChanged(index(row), index(row));
    scheduleSave();
}

void VideoLibraryModel::save()
{
    m_saveTimer.stop();
    QJsonArray arr;
    for (const VideoItem &v : m_items)
        arr.append(v.toJson());
    QSaveFile f(QDir(m_dir).filePath(QStringLiteral("library.json")));
    if (!f.open(QIODevice::WriteOnly))
        return;
    QJsonArray ignored;
    for (const QString &p : m_ignored)
        if (QFileInfo::exists(p))
            ignored.append(p);
    f.write(QJsonDocument(QJsonObject{{"version", 2}, {"videos", arr}, {"ignored", ignored}})
                .toJson(QJsonDocument::Indented));
    f.commit();
}

void VideoLibraryModel::scheduleSave()
{
    m_saveTimer.start();
}

void VideoLibraryModel::setBusy(bool busy)
{
    const bool before = m_busy > 0;
    m_busy = qMax(0, m_busy + (busy ? 1 : -1));
    if (before != (m_busy > 0))
        emit busyChanged(m_busy > 0);
}

} // namespace mt
