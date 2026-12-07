#pragma once

#include "core/MediaInfo.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QSize>
#include <QHash>
#include <QSet>
#include <QPixmap>
#include <QStringList>
#include <QTimer>
#include <QVector>

namespace mt {

class ProcessPool;

struct VideoItem
{
    QString id;
    QString path;
    QString title;
    QStringList tags;
    bool favorite = false;
    QDateTime addedAt;
    MediaInfo info;
    bool probed = false;
    bool missing = false;   // fichier déplacé ou supprimé (non sauvegardé)
    QSize imageSize;        // images : dimensions lues sans FFmpeg
    QString youtubeId;      // vidéo publiée sur YouTube depuis le dépôt
    QDateTime youtubeAt;

    int kind() const;       // vault::Kind

    QJsonObject toJson() const;
    static VideoItem fromJson(const QJsonObject &obj);
};

// Le dépôt de vidéos : liste persistante (JSON) + miniatures générées par ffmpeg.
class VideoLibraryModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        PathRole,
        TitleRole,
        TagsRole,
        FavoriteRole,
        AddedRole,
        DurationRole,
        SizeRole,
        ThumbnailRole,
        SubtitleRole,
        BadgeRole,
        MissingRole,
        SearchTextRole,
        KindRole,
        YouTubeRole,
    };

    explicit VideoLibraryModel(const QString &storageDir = {}, QObject *parent = nullptr);
    ~VideoLibraryModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const VideoItem &item(int row) const { return m_items.at(row); }
    int rowOf(const QString &id) const;
    QString storageDirectory() const { return m_dir; }
    QString vaultDirectory() const;
    void setVaultDirectory(const QString &dir);
    bool isInVault(const QString &path) const;
    bool isBusy() const { return m_busy > 0; }

    static QStringList videoExtensions();
    static bool isVideoFile(const QString &path);
    // Dossiers parcourus récursivement, fichiers non vidéo ignorés.
    static QStringList collectVideos(const QStringList &paths);
    // Idem pour tous les médias du dépôt : vidéos, images et audio.
    static QStringList collectMedia(const QStringList &paths);

    // Ajoute des médias (copiés dans le dépôt si copyToVault). Renvoie le nombre à ajouter.
    int importFiles(const QStringList &paths, bool copyToVault);
    // Synchronise avec le dossier du dépôt : nouveaux fichiers ajoutés, fichiers absents signalés.
    void syncVault();
    // Suit (ou cesse de suivre) le dossier du dépôt pour voir apparaître les fichiers ajoutés.
    void setWatchVault(bool on);
    // Cherche les fichiers introuvables dans un dossier (par nom). Renvoie le nombre retrouvé.
    int relinkMissing(const QString &searchDir);
    bool relink(int row, const QString &newPath);
    int removeMissing();
    int missingCount() const;
    void setPublished(int row, const QString &youtubeId);
    void removeRows(QList<int> rows, bool deleteVaultFiles);
    void setTitle(int row, const QString &title);
    void setTags(int row, const QStringList &tags);
    void setFavorite(int row, bool favorite);
    void refreshMetadata();
    QStringList allTags() const;

    void load();
    void save();

signals:
    void busyChanged(bool busy);
    void importFinished(int added);
    // Fichiers ajoutés par un import (chemins dans le dépôt après copie éventuelle).
    void mediaImported(const QStringList &paths);
    void vaultSynced(int added);

private:
    void addPaths(QStringList paths);
    void analyzeImage(const QString &id);
    void updateWatchedDirs();
    void analyze(const QString &id);
    void generateThumbnail(const QString &id);
    QString thumbnailPath(const QString &id) const;
    void scheduleSave();
    void setBusy(bool busy);

    QString m_dir;
    QVector<VideoItem> m_items;
    mutable QHash<QString, QPixmap> m_thumbs;
    ProcessPool *m_pool;
    QTimer m_saveTimer;
    QTimer m_syncTimer;
    QFileSystemWatcher *m_watcher = nullptr;
    QSet<QString> m_ignored; // fichiers du dossier retirés volontairement du dépôt
    bool m_copying = false;
    bool m_scanning = false;
    bool m_syncPending = false;
    int m_busy = 0;
};

} // namespace mt
