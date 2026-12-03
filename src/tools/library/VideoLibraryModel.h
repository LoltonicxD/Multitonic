#pragma once

#include "core/MediaInfo.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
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

    // Ajoute des vidéos (copiées dans le dépôt si copyToVault). Renvoie le nombre ajouté.
    int importFiles(const QStringList &paths, bool copyToVault);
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

private:
    void addPaths(const QStringList &paths);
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
    int m_busy = 0;
};

} // namespace mt
