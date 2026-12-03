#include "tools/studio/Source.h"

#include "tools/studio/Sources.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QUuid>

#include <atomic>

namespace mt::studio {

namespace {
std::atomic<int> g_mixerRate{48000};
QMutex g_canvasMutex;
QSize g_canvas(1920, 1080);
} // namespace

QList<SourceTypeInfo> sourceTypes()
{
    return {
        {"display", QObject::tr("Capture d'écran"), "studio-monitor", true, false,
         QObject::tr("Tout un écran (Desktop Duplication, GDI, X11…).")},
        {"window", QObject::tr("Capture de fenêtre"), "studio-window", true, false,
         QObject::tr("Une fenêtre précise, même partiellement couverte.")},
        {"game", QObject::tr("Capture de jeu"), "studio-gamepad", true, false,
         QObject::tr("Un jeu en plein écran ou fenêtré, à haute cadence.")},
        {"camera", QObject::tr("Périphérique de capture vidéo"), "studio-video", true, false,
         QObject::tr("Webcam, carte d'acquisition, caméra virtuelle.")},
        {"media", QObject::tr("Source média"), "film", true, true,
         QObject::tr("Vidéo ou son local, ou flux réseau (RTMP, HLS, SRT…).")},
        {"image", QObject::tr("Image"), "image", true, false, QObject::tr("PNG, JPEG, GIF animé, WebP…")},
        {"text", QObject::tr("Texte"), "type", true, false, QObject::tr("Titre, bandeau, texte lu depuis un fichier.")},
        {"color", QObject::tr("Couleur unie"), "studio-square", true, false, QObject::tr("Un aplat de couleur.")},
        {"scene", QObject::tr("Scène"), "studio-layers", true, false, QObject::tr("Une autre scène, imbriquée.")},
        {"audio_in", QObject::tr("Capture audio (entrée)"), "studio-mic", false, true,
         QObject::tr("Micro, entrée ligne, interface audio.")},
        {"audio_out", QObject::tr("Capture audio (sortie)"), "studio-speaker", false, true,
         QObject::tr("Le son d'une sortie : haut-parleurs, casque…")},
    };
}

const SourceTypeInfo *findSourceType(const QString &id)
{
    static const QList<SourceTypeInfo> types = sourceTypes();
    for (const SourceTypeInfo &t : types)
        if (t.id == id)
            return &t;
    return nullptr;
}

QVariantMap AudioParams::toMap() const
{
    QVariantList f;
    for (const FilterInstance &x : filters)
        f.append(x.toMap());
    return {{"volume", volume},   {"muted", muted},       {"monitoring", monitoring}, {"tracks", tracks},
            {"balance", balance}, {"mono", mono},         {"sync", syncOffsetMs},     {"filters", f}};
}

AudioParams AudioParams::fromMap(const QVariantMap &m)
{
    AudioParams p;
    p.volume = float(qBound(0.0, m.value("volume", 1.0).toDouble(), 20.0));
    p.muted = m.value("muted", false).toBool();
    p.monitoring = qBound(0, m.value("monitoring", 0).toInt(), 2);
    p.tracks = m.value("tracks", 1).toInt() & 0x3F;
    p.balance = float(qBound(0.0, m.value("balance", 0.5).toDouble(), 1.0));
    p.mono = m.value("mono", false).toBool();
    p.syncOffsetMs = qBound(-950, m.value("sync", 0).toInt(), 20000);
    for (const QVariant &v : m.value("filters").toList())
        p.filters.append(FilterInstance::fromMap(v.toMap()));
    return p;
}

// ---------------------------------------------------------------------------

Source::Source(const QString &id, const QString &type, QObject *parent)
    : QObject(parent), m_id(id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id), m_type(type)
{
    m_ring = std::make_shared<AudioRing>(48000 * 3);
    const SourceTypeInfo *info = findSourceType(type);
    m_name = info ? info->label : type;
}

Source::~Source() = default;

void Source::setName(const QString &name)
{
    if (name == m_name)
        return;
    m_name = name;
    emit renamed(name);
}

void Source::setSettings(const QVariantMap &settings)
{
    m_settings = settings;
    reload();
    emit settingsChanged();
}

QList<FilterInstance> Source::videoFilters() const
{
    QMutexLocker lock(&m_mutex);
    return m_videoFilters;
}

void Source::setVideoFilters(const QList<FilterInstance> &filters)
{
    {
        QMutexLocker lock(&m_mutex);
        m_videoFilters = filters;
    }
    emit filtersChanged();
}

void Source::setAudioParams(const AudioParams &p)
{
    const bool filtersChanged = p.filters.size() != m_audio.filters.size();
    m_audio = p;
    emit audioParamsChanged();
    if (filtersChanged)
        emit this->filtersChanged();
}

bool Source::hasVideo() const
{
    const SourceTypeInfo *t = findSourceType(m_type);
    return t && t->video;
}

bool Source::hasAudio() const
{
    const SourceTypeInfo *t = findSourceType(m_type);
    return t && t->audio;
}

QImage Source::frame() const
{
    QMutexLocker lock(&m_mutex);
    return m_frame;
}

QSize Source::size() const
{
    QMutexLocker lock(&m_mutex);
    return m_frame.size();
}

QString Source::status() const
{
    QMutexLocker lock(&m_mutex);
    return m_status;
}

void Source::reload()
{
    stop();
    start();
}

void Source::setMixerSampleRate(int rate)
{
    g_mixerRate = rate;
}

int Source::mixerSampleRate()
{
    return g_mixerRate;
}

void Source::setCanvasSize(const QSize &size)
{
    QMutexLocker lock(&g_canvasMutex);
    g_canvas = size;
}

QSize Source::canvasSize()
{
    QMutexLocker lock(&g_canvasMutex);
    return g_canvas;
}

QVariantMap Source::toMap() const
{
    QVariantList vf;
    for (const FilterInstance &f : videoFilters())
        vf.append(f.toMap());
    return {{"id", m_id},     {"type", m_type},          {"name", m_name},   {"settings", m_settings},
            {"filters", vf},  {"audio", m_audio.toMap()}, {"global", m_global}};
}

void Source::publish(const QImage &image)
{
    QSize old;
    {
        QMutexLocker lock(&m_mutex);
        old = m_frame.size();
        m_frame = image;
    }
    if (old != image.size())
        QMetaObject::invokeMethod(this, [this, s = image.size()] { emit sizeChanged(s); }, Qt::QueuedConnection);
}

void Source::pushAudio(const float *stereo, int frames)
{
    m_ring->push(stereo, frames);
}

void Source::setStatus(const QString &status)
{
    {
        QMutexLocker lock(&m_mutex);
        if (m_status == status)
            return;
        m_status = status;
    }
    QMetaObject::invokeMethod(this, [this, status] { emit statusChanged(status); }, Qt::QueuedConnection);
}

QVariant Source::setting(const QString &key) const
{
    return m_settings.value(key);
}

Source *Source::create(const QString &type, const QString &id)
{
    return createSourceImpl(type, id);
}

// ---------------------------------------------------------------------------
// Texte
// ---------------------------------------------------------------------------
QImage renderTextImage(const QVariantMap &s)
{
    QString text = s.value("text").toString();
    if (text.isEmpty())
        text = QStringLiteral(" ");
    QFont font(s.value("font", QStringLiteral("Segoe UI")).toString());
    font.setPixelSize(qMax(4, s.value("size", 72).toInt()));
    font.setBold(s.value("bold", true).toBool());
    font.setItalic(s.value("italic", false).toBool());
    font.setUnderline(s.value("underline", false).toBool());
    const QColor color(s.value("color", QStringLiteral("#ffffffff")).toString());
    const bool outline = s.value("outline", false).toBool();
    const double outlineSize = s.value("outlineSize", 4).toDouble();
    const QColor outlineColor(s.value("outlineColor", QStringLiteral("#ff000000")).toString());
    const bool shadow = s.value("shadow", false).toBool();
    const QColor shadowColor(s.value("shadowColor", QStringLiteral("#b4000000")).toString());
    QColor bg(s.value("background", QStringLiteral("#00000000")).toString());
    const double bgOpacity = s.value("bgOpacity", 0).toDouble() / 100.0;
    bg.setAlphaF(bg.alphaF() * bgOpacity);
    const int padding = s.value("padding", 16).toInt();
    const QString align = s.value("align", QStringLiteral("left")).toString();
    const int wrapWidth = s.value("wrap", false).toBool() ? qMax(16, s.value("wrapWidth", 800).toInt()) : 0;

    const QFontMetricsF fm(font);
    // Découpage en lignes (avec retour automatique si demandé).
    QStringList lines;
    for (const QString &para : text.split(QLatin1Char('\n'))) {
        if (wrapWidth <= 0) {
            lines.append(para);
            continue;
        }
        QString cur;
        for (const QString &word : para.split(QLatin1Char(' '))) {
            const QString cand = cur.isEmpty() ? word : cur + QLatin1Char(' ') + word;
            if (!cur.isEmpty() && fm.horizontalAdvance(cand) > wrapWidth) {
                lines.append(cur);
                cur = word;
            } else {
                cur = cand;
            }
        }
        lines.append(cur);
    }
    double width = 1;
    for (const QString &l : lines)
        width = std::max(width, fm.horizontalAdvance(l));
    if (wrapWidth > 0)
        width = std::max(width, double(wrapWidth));
    const double lineH = fm.lineSpacing();
    const double extra = (outline ? outlineSize : 0) + (shadow ? 4 : 0);
    const QSize size(int(std::ceil(width + padding * 2 + extra * 2)),
                     int(std::ceil(lineH * lines.size() + padding * 2 + extra * 2)));
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    if (bg.alpha() > 0)
        p.fillRect(img.rect(), bg);

    QPainterPath path;
    for (int i = 0; i < lines.size(); ++i) {
        const double lw = fm.horizontalAdvance(lines.at(i));
        double x = padding + extra;
        if (align == QLatin1String("center"))
            x += (width - lw) / 2;
        else if (align == QLatin1String("right"))
            x += width - lw;
        path.addText(QPointF(x, padding + extra + fm.ascent() + i * lineH), font, lines.at(i));
    }
    if (shadow) {
        p.save();
        p.translate(4, 4);
        p.fillPath(path, shadowColor);
        p.restore();
    }
    if (outline && outlineSize > 0) {
        QPen pen(outlineColor, outlineSize * 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.strokePath(path, pen);
    }
    p.fillPath(path, color);
    const double opacity = s.value("opacity", 100).toDouble() / 100.0;
    p.end();
    if (opacity < 0.999) {
        QImage faded(img.size(), QImage::Format_ARGB32_Premultiplied);
        faded.fill(Qt::transparent);
        QPainter fp(&faded);
        fp.setOpacity(opacity);
        fp.drawImage(0, 0, img);
        return faded;
    }
    return img;
}

} // namespace mt::studio
