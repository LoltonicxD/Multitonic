#pragma once

#include "core/MediaInfo.h"
#include "tools/editor/EditProject.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QVector>

namespace mt {
class ProcessPool;
}

namespace mt::editor {

struct MediaEntry
{
    QString path;
    MediaKind kind = MediaKind::Video;
    MediaInfo info;
    bool probed = false;
    bool failed = false;
    QString error;
    QImage thumbnail;           // vignette (160×90)
    QVector<QImage> strip;      // images réparties sur la durée (pellicule de la timeline)
    QVector<float> peaks;       // forme d'onde : un pic par 1/50 s, 0–1

    double duration() const { return kind == MediaKind::Image ? 0 : info.duration; }
    bool isUsable() const { return probed && !failed; }
};

// Médias du projet : analyse (ffprobe), vignettes, pellicules et formes d'onde, en arrière-plan.
class MediaPool : public QObject
{
    Q_OBJECT
public:
    static constexpr int kPeaksPerSecond = 50;

    explicit MediaPool(QObject *parent = nullptr);

    // Ajoute des fichiers (ignorés s'ils y sont déjà) et lance leur analyse.
    void add(const QStringList &paths);
    void remove(const QString &path);
    void clear();
    QStringList paths() const { return m_order; }
    const MediaEntry *entry(const QString &path) const;
    bool contains(const QString &path) const { return m_entries.contains(path); }

    // Image de la pellicule la plus proche de « seconds » (nulle si pas encore prête).
    QImage stripFrame(const QString &path, double seconds) const;

    static bool isSupported(const QString &path);
    static QStringList supportedExtensions();
    static QStringList collect(const QStringList &paths);

signals:
    void entryAdded(const QString &path);
    void entryChanged(const QString &path);
    // Analyse terminée : le média peut être placé sur la timeline.
    void entryReady(const QString &path);

private:
    void probe(const QString &path);
    void generateStrip(const QString &path, bool keyframesOnly = true);
    void generateWaveform(const QString &path);

    QHash<QString, MediaEntry> m_entries;
    QStringList m_order;
    ProcessPool *m_probes;
    ProcessPool *m_workers;
};

} // namespace mt::editor
