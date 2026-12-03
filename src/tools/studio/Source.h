#pragma once

#include "tools/studio/AudioDsp.h"
#include "tools/studio/Properties.h"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSize>
#include <QString>
#include <QVariantMap>

#include <memory>

namespace mt::studio {

struct SourceTypeInfo
{
    QString id;
    QString label;
    QString icon;
    bool video = true;
    bool audio = false;
    QString description;
};
QList<SourceTypeInfo> sourceTypes();
const SourceTypeInfo *findSourceType(const QString &id);

// Paramètres audio d'une source (mixeur et « Propriétés audio avancées »).
struct AudioParams
{
    float volume = 1.0f;         // gain linéaire du fader (1 = 0 dB)
    bool muted = false;
    int monitoring = 0;          // 0 désactivé, 1 écoute seulement (sortie coupée), 2 écoute et sortie
    int tracks = 0b000001;       // pistes 1..6
    float balance = 0.5f;        // 0 gauche, 0,5 centre, 1 droite
    bool mono = false;
    int syncOffsetMs = 0;
    QList<FilterInstance> filters;

    QVariantMap toMap() const;
    static AudioParams fromMap(const QVariantMap &m);
};

// Liste d'options pour une propriété « scène imbriquée » (fournie par le modèle).
using SceneOptions = QList<QPair<QString, QVariant>>;
PropertyList sourceProperties(const QString &type, const SceneOptions &scenes = {});

// Source : produit des images (et/ou du son). Vit dans le fil de l'interface ; ses images
// sont lues par le fil de rendu (frame() est protégé), son audio par le mixeur (AudioRing).
class Source : public QObject
{
    Q_OBJECT
public:
    Source(const QString &id, const QString &type, QObject *parent = nullptr);
    ~Source() override;

    // Fabrique : instancie la classe adaptée au type.
    static Source *create(const QString &type, const QString &id);

    QString id() const { return m_id; }
    QString type() const { return m_type; }
    QString name() const { return m_name; }
    void setName(const QString &name);
    bool isGlobal() const { return m_global; }
    void setGlobal(bool g) { m_global = g; }

    QVariantMap settings() const { return m_settings; }
    void setSettings(const QVariantMap &settings);

    QList<FilterInstance> videoFilters() const;
    void setVideoFilters(const QList<FilterInstance> &filters);
    AudioParams &audio() { return m_audio; }
    const AudioParams &audio() const { return m_audio; }
    void setAudioParams(const AudioParams &p);

    bool hasVideo() const;
    bool hasAudio() const;
    // Image courante (thread-safe). Nulle tant que rien n'est capturé.
    QImage frame() const;
    QSize size() const;
    std::shared_ptr<AudioRing> audioRing() const { return m_ring; }
    QString status() const;

    // Démarre / arrête la capture (appelé par le modèle).
    virtual void start() {}
    virtual void stop() {}
    // Rechargement après changement des réglages (par défaut : arrêt puis redémarrage).
    virtual void reload();
    // Fréquence du mixeur (les captures audio s'y adaptent).
    static void setMixerSampleRate(int rate);
    static int mixerSampleRate();
    // Taille du canevas (certaines sources s'y limitent).
    static void setCanvasSize(const QSize &size);
    static QSize canvasSize();

    QVariantMap toMap() const;

signals:
    void renamed(const QString &name);
    void settingsChanged();
    void filtersChanged();
    void audioParamsChanged();
    void statusChanged(const QString &status);
    void sizeChanged(const QSize &size);

protected:
    void publish(const QImage &image); // depuis n'importe quel fil
    void pushAudio(const float *stereo, int frames);
    void setStatus(const QString &status); // depuis n'importe quel fil
    QVariant setting(const QString &key) const;

    QString m_id;
    QString m_type;
    QString m_name;
    bool m_global = false;
    QVariantMap m_settings;
    AudioParams m_audio;
    std::shared_ptr<AudioRing> m_ring;

private:
    mutable QMutex m_mutex;
    QImage m_frame;
    QList<FilterInstance> m_videoFilters;
    QString m_status;
};

// Image d'un texte selon les réglages d'une source « Texte » (exposé pour les tests).
QImage renderTextImage(const QVariantMap &settings);

} // namespace mt::studio
