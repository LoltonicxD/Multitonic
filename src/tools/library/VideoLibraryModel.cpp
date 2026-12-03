#include "tools/library/VideoLibraryModel.h"

#include "core/FFmpeg.h"
#include "core/Format.h"
#include "core/ProcessPool.h"

#include <QDir>
#include <QSet>
#include <algorithm>
#include <functional>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <QtConcurrent>

namespace mt {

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
    };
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
    case SubtitleRole: {
        if (v.missing)
            return tr("Fichier introuvable");
        if (!v.probed)
            return tr("Analyse…");
        QStringList parts;
        if (v.info.hasVideo)
            parts << v.info.scanLabel() << prettyCodecName(v.info.videoCodec);
        parts << fmt::size(v.info.size);
        parts.removeAll(QString());
        return parts.join(QStringLiteral(" · "));
    }
    case BadgeRole:
        return v.info.duration > 0 ? fmt::duration(v.info.duration) : QString();
    case SearchTextRole:
        return QStringList{v.title, QFileInfo(v.path).fileName(), v.tags.join(' '),
                           v.info.scanLabel(), prettyCodecName(v.info.videoCodec),
                           v.info.videoCodec, prettyCodecName(v.info.audioCodec)}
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
    const QString custom = QSettings().value("library/vaultDir").toString();
    if (!custom.isEmpty())
        return custom;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
        .filePath(QStringLiteral("Multitonic"));
}

void VideoLibraryModel::setVaultDirectory(const QString &dir)
{
    QSettings().setValue("library/vaultDir", dir);
}

bool VideoLibraryModel::isInVault(const QString &path) const
{
    const QString vault = QDir(vaultDirectory()).absolutePath() + '/';
    return QFileInfo(path).absoluteFilePath().startsWith(vault, Qt::CaseInsensitive);
}

QStringList VideoLibraryModel::videoExtensions()
{
    return {"mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "flv", "mpg", "mpeg", "m2v",
            "vob", "ts", "mts", "m2ts", "mxf", "3gp", "ogv", "dv", "f4v", "asf", "rm", "rmvb"};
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
    for (const QString &f : collectVideos(paths))
        if (!known.contains(f))
            fresh << f;
    if (fresh.isEmpty()) {
        emit importFinished(0);
        return 0;
    }

    if (!copyToVault) {
        addPaths(fresh);
        emit importFinished(int(fresh.size()));
        return int(fresh.size());
    }

    // Copie en arrière-plan : les vidéos peuvent peser plusieurs Go.
    const QString vault = vaultDirectory();
    setBusy(true);
    auto *watcher = new QFutureWatcher<QStringList>(this);
    connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
        const QStringList copied = watcher->result();
        watcher->deleteLater();
        setBusy(false);
        addPaths(copied);
        emit importFinished(int(copied.size()));
    });
    watcher->setFuture(QtConcurrent::run([fresh, vault]() {
        QStringList copied;
        QDir().mkpath(vault);
        for (const QString &src : fresh) {
            const QFileInfo fi(src);
            QString dst = QDir(vault).filePath(fi.fileName());
            int n = 2;
            while (QFileInfo::exists(dst))
                dst = QDir(vault).filePath(QStringLiteral("%1 (%2).%3")
                                               .arg(fi.completeBaseName()).arg(n++).arg(fi.suffix()));
            if (QFile::copy(src, dst))
                copied << dst;
        }
        return copied;
    }));
    return int(fresh.size());
}

void VideoLibraryModel::addPaths(const QStringList &paths)
{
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

void VideoLibraryModel::analyze(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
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
        if (!v.missing && (!v.probed || !v.info.valid || !QFileInfo::exists(thumbnailPath(v.id))))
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
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value("videos").toArray();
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
        if (!v.missing && (!v.probed || (v.info.hasVideo && !QFileInfo::exists(thumbnailPath(v.id)))))
            analyze(v.id);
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
    f.write(QJsonDocument(QJsonObject{{"version", 1}, {"videos", arr}}).toJson(QJsonDocument::Indented));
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
