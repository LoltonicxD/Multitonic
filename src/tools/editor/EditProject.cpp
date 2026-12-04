#include "tools/editor/EditProject.h"

#include "tools/editor/Effects.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

QString colorName(const QColor &c)
{
    return c.name(QColor::HexArgb);
}

QColor colorFrom(const QJsonValue &v, const QColor &fallback)
{
    const QColor c(v.toString());
    return c.isValid() ? c : fallback;
}

TextAnimation animationFrom(const QString &s, TextAnimation fallback)
{
    for (const TextAnimationKind &k : textAnimations())
        if (k.key == s)
            return k.id;
    return fallback;
}

QString animationKey(TextAnimation a)
{
    for (const TextAnimationKind &k : textAnimations())
        if (k.id == a)
            return k.key;
    return QStringLiteral("none");
}

TextLoop loopFrom(const QString &s)
{
    for (const TextLoopKind &k : textLoops())
        if (k.key == s)
            return k.id;
    return TextLoop::None;
}

QString loopKey(TextLoop l)
{
    for (const TextLoopKind &k : textLoops())
        if (k.id == l)
            return k.key;
    return QStringLiteral("none");
}

} // namespace

const QVector<TextAnimationKind> &textAnimations()
{
    static const QVector<TextAnimationKind> list{
        {TextAnimation::None, "none", QObject::tr("Aucune")},
        {TextAnimation::Fade, "fade", QObject::tr("Fondu")},
        {TextAnimation::Pop, "pop", QObject::tr("Apparition (pop)")},
        {TextAnimation::SlideUp, "slide", QObject::tr("Glissement vers le haut")},
        {TextAnimation::SlideDown, "slidedown", QObject::tr("Glissement vers le bas")},
        {TextAnimation::SlideLeft, "slideleft", QObject::tr("Glissement vers la gauche")},
        {TextAnimation::SlideRight, "slideright", QObject::tr("Glissement vers la droite")},
        {TextAnimation::Zoom, "zoom", QObject::tr("Zoom")},
        {TextAnimation::Typewriter, "typewriter", QObject::tr("Machine à écrire")},
        {TextAnimation::Letters, "letters", QObject::tr("Lettre par lettre")},
        {TextAnimation::Blur, "blur", QObject::tr("Mise au point (flou)")},
        {TextAnimation::Bounce, "bounce", QObject::tr("Rebond")},
        {TextAnimation::Spin, "spin", QObject::tr("Tourbillon")},
        {TextAnimation::Wipe, "wipe", QObject::tr("Révélation")},
    };
    return list;
}

const QVector<TextLoopKind> &textLoops()
{
    static const QVector<TextLoopKind> list{
        {TextLoop::None, "none", QObject::tr("Aucune")},
        {TextLoop::Pulse, "pulse", QObject::tr("Pulsation")},
        {TextLoop::Swing, "swing", QObject::tr("Balancement")},
        {TextLoop::Wave, "wave", QObject::tr("Vague")},
        {TextLoop::Blink, "blink", QObject::tr("Clignotement")},
        {TextLoop::Float, "float", QObject::tr("Flottement")},
        {TextLoop::Shake, "shake", QObject::tr("Tremblement")},
    };
    return list;
}

const QVector<AspectRatio> &aspectRatios()
{
    static const QVector<AspectRatio> list{
        {"16:9", QObject::tr("16:9 — YouTube, écran large"), 16, 9},
        {"9:16", QObject::tr("9:16 — TikTok, Reels, Shorts"), 9, 16},
        {"1:1", QObject::tr("1:1 — carré"), 1, 1},
        {"4:5", QObject::tr("4:5 — Instagram portrait"), 4, 5},
        {"4:3", QObject::tr("4:3 — classique"), 4, 3},
        {"21:9", QObject::tr("21:9 — cinémascope"), 21, 9},
    };
    return list;
}

QString mediaKindName(MediaKind k)
{
    switch (k) {
    case MediaKind::Video: return QStringLiteral("video");
    case MediaKind::Image: return QStringLiteral("image");
    case MediaKind::Audio: return QStringLiteral("audio");
    }
    return QStringLiteral("video");
}

MediaKind mediaKindFromName(const QString &s)
{
    if (s == QLatin1String("image"))
        return MediaKind::Image;
    if (s == QLatin1String("audio"))
        return MediaKind::Audio;
    return MediaKind::Video;
}

QStringList imageExtensions()
{
    return {"png", "jpg", "jpeg", "bmp", "webp", "tif", "tiff", "heic"};
}

QStringList audioExtensions()
{
    return {"mp3", "wav", "aac", "m4a", "flac", "ogg", "opus", "wma", "aif", "aiff"};
}

MediaKind guessMediaKind(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (imageExtensions().contains(ext))
        return MediaKind::Image;
    if (audioExtensions().contains(ext))
        return MediaKind::Audio;
    return MediaKind::Video;
}

// ---------------------------------------------------------------------------
// Sérialisation des clips
// ---------------------------------------------------------------------------

QJsonObject ClipEffect::toJson() const
{
    return {{"id", id}, {"amount", amount}};
}

ClipEffect ClipEffect::fromJson(const QJsonObject &o)
{
    ClipEffect e;
    e.id = o.value("id").toString();
    e.amount = o.value("amount").toDouble(50);
    return e;
}

QJsonObject VideoClip::toJson() const
{
    QJsonObject o{{"id", id},         {"path", path},   {"kind", mediaKindName(kind)},
                  {"sourceDuration", sourceDuration}, {"hasAudio", hasAudio},
                  {"in", in},         {"out", out},     {"speed", speed},
                  {"volume", volume}, {"muted", muted}, {"fit", fit == FitMode::Fill ? "fill" : "fit"},
                  {"zoom", zoom}};
    const QJsonObject c = color.toJson();
    if (!c.isEmpty())
        o.insert("color", c);
    if (!effects.isEmpty()) {
        QJsonArray fx;
        for (const ClipEffect &e : effects)
            fx.append(e.toJson());
        o.insert("effects", fx);
    }
    if (!zoomKeys.isEmpty()) {
        QJsonArray keys;
        for (const ZoomKey &k : zoomKeys)
            keys.append(k.toJson());
        o.insert("zoomKeys", keys);
    }
    if (!transition.isEmpty()) {
        o.insert("transition", transition);
        o.insert("transitionDuration", transitionDuration);
    }
    return o;
}

VideoClip VideoClip::fromJson(const QJsonObject &o)
{
    VideoClip c;
    c.id = o.value("id").toString();
    c.path = o.value("path").toString();
    c.kind = mediaKindFromName(o.value("kind").toString());
    c.sourceDuration = o.value("sourceDuration").toDouble();
    c.hasAudio = o.value("hasAudio").toBool();
    c.in = o.value("in").toDouble();
    c.out = o.value("out").toDouble();
    c.speed = o.value("speed").toDouble(1);
    c.volume = o.value("volume").toDouble(1);
    c.muted = o.value("muted").toBool();
    c.fit = o.value("fit").toString() == QLatin1String("fill") ? FitMode::Fill : FitMode::Fit;
    c.zoom = o.value("zoom").toDouble(1);
    c.color = ColorGrade::fromJson(o.value("color").toObject());
    for (const QJsonValue &v : o.value("effects").toArray())
        c.effects.append(ClipEffect::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value("zoomKeys").toArray())
        c.zoomKeys.append(ZoomKey::fromJson(v.toObject()));
    c.transition = o.value("transition").toString();
    c.transitionDuration = o.value("transitionDuration").toDouble(0.5);
    return c;
}

QJsonObject TextClip::toJson() const
{
    return {{"id", id},
            {"text", text},
            {"start", start},
            {"duration", duration},
            {"font", font},
            {"size", size},
            {"color", colorName(color)},
            {"gradient", gradient},
            {"color2", colorName(color2)},
            {"gradientAngle", gradientAngle},
            {"bold", bold},
            {"italic", italic},
            {"letterSpacing", letterSpacing},
            {"outline", outline},
            {"outlineColor", colorName(outlineColor)},
            {"shadow", shadow},
            {"shadowColor", colorName(shadowColor)},
            {"shadowBlur", shadowBlur},
            {"shadowDistance", shadowDistance},
            {"glow", glow},
            {"glowColor", colorName(glowColor)},
            {"glowSize", glowSize},
            {"background", background},
            {"backgroundColor", colorName(backgroundColor)},
            {"x", position.x()},
            {"y", position.y()},
            {"animationIn", animationKey(animationIn)},
            {"animationOut", animationKey(animationOut)},
            {"loop", loopKey(loop)},
            {"animationDuration", animationDuration}};
}

TextClip TextClip::fromJson(const QJsonObject &o)
{
    TextClip t;
    t.id = o.value("id").toString();
    t.text = o.value("text").toString();
    t.start = o.value("start").toDouble();
    t.duration = o.value("duration").toDouble(3);
    t.font = o.value("font").toString(t.font);
    t.size = o.value("size").toDouble(t.size);
    t.color = colorFrom(o.value("color"), t.color);
    t.gradient = o.value("gradient").toBool();
    t.color2 = colorFrom(o.value("color2"), t.color2);
    t.gradientAngle = o.value("gradientAngle").toDouble(t.gradientAngle);
    t.bold = o.value("bold").toBool(t.bold);
    t.italic = o.value("italic").toBool();
    t.letterSpacing = o.value("letterSpacing").toDouble();
    t.outline = o.value("outline").toDouble();
    t.outlineColor = colorFrom(o.value("outlineColor"), t.outlineColor);
    t.shadow = o.value("shadow").toBool(t.shadow);
    t.shadowColor = colorFrom(o.value("shadowColor"), t.shadowColor);
    t.shadowBlur = o.value("shadowBlur").toDouble(t.shadowBlur);
    t.shadowDistance = o.value("shadowDistance").toDouble(t.shadowDistance);
    t.glow = o.value("glow").toBool();
    t.glowColor = colorFrom(o.value("glowColor"), t.glowColor);
    t.glowSize = o.value("glowSize").toDouble(t.glowSize);
    t.background = o.value("background").toBool();
    t.backgroundColor = colorFrom(o.value("backgroundColor"), t.backgroundColor);
    t.position = QPointF(o.value("x").toDouble(0.5), o.value("y").toDouble(0.82));
    if (o.contains("animationIn")) {
        t.animationIn = animationFrom(o.value("animationIn").toString(), TextAnimation::None);
        t.animationOut = animationFrom(o.value("animationOut").toString(), TextAnimation::None);
    } else {
        // Projets 0.3 – 0.6 : une seule animation ; la sortie était toujours un fondu.
        const QString legacy = o.value("animation").toString("fade");
        t.animationIn = animationFrom(legacy, TextAnimation::None);
        t.animationOut = t.animationIn == TextAnimation::None ? TextAnimation::None : TextAnimation::Fade;
    }
    t.loop = loopFrom(o.value("loop").toString());
    t.animationDuration = o.value("animationDuration").toDouble(t.animationDuration);
    return t;
}

QJsonObject AudioClip::toJson() const
{
    return {{"id", id},         {"path", path},     {"sourceDuration", sourceDuration},
            {"start", start},   {"in", in},         {"out", out},
            {"volume", volume}, {"fadeIn", fadeIn}, {"fadeOut", fadeOut}};
}

AudioClip AudioClip::fromJson(const QJsonObject &o)
{
    AudioClip a;
    a.id = o.value("id").toString();
    a.path = o.value("path").toString();
    a.sourceDuration = o.value("sourceDuration").toDouble();
    a.start = o.value("start").toDouble();
    a.in = o.value("in").toDouble();
    a.out = o.value("out").toDouble();
    a.volume = o.value("volume").toDouble(1);
    a.fadeIn = o.value("fadeIn").toDouble();
    a.fadeOut = o.value("fadeOut").toDouble();
    return a;
}

// ---------------------------------------------------------------------------
// EditProject
// ---------------------------------------------------------------------------

QString EditProject::newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(10);
}

double EditProject::aspectValue() const
{
    for (const AspectRatio &a : aspectRatios())
        if (a.id == aspect)
            return double(a.w) / a.h;
    return 16.0 / 9.0;
}

QSize EditProject::frameSize(int shortSide) const
{
    const double r = aspectValue();
    auto even = [](double v) { return std::max(2, int(std::lround(v / 2.0)) * 2); };
    if (r >= 1)
        return {even(shortSide * r), even(shortSide)};
    return {even(shortSide), even(shortSide / r)};
}

double EditProject::transitionAfter(int i) const
{
    if (i < 0 || i + 1 >= video.size())
        return 0;
    const VideoClip &a = video.at(i);
    if (a.transition.isEmpty() || a.transitionDuration <= 0)
        return 0;
    const double limit = 0.45 * std::min(a.length(), video.at(i + 1).length());
    return std::clamp(a.transitionDuration, 0.0, limit);
}

double EditProject::clipStart(int i) const
{
    double t = 0;
    for (int k = 0; k < i && k < video.size(); ++k)
        t += video.at(k).length() - transitionAfter(k);
    return t;
}

double EditProject::videoDuration() const
{
    if (video.isEmpty())
        return 0;
    return clipEnd(video.size() - 1);
}

double EditProject::duration() const
{
    double d = videoDuration();
    for (const TextClip &t : texts)
        d = std::max(d, t.end());
    for (const AudioClip &a : audio)
        d = std::max(d, a.end());
    for (const TextClip &t : subtitles)
        d = std::max(d, t.end());
    return d;
}

QVector<int> EditProject::clipsAt(double t) const
{
    QVector<int> out;
    double start = 0;
    for (int i = 0; i < video.size(); ++i) {
        const double end = start + video.at(i).length();
        if (t >= start && t < end)
            out.append(i);
        start = end - transitionAfter(i);
        if (start > t)
            break;
    }
    // Instant final exact : dernière image du dernier clip.
    if (out.isEmpty() && !video.isEmpty() && std::abs(t - videoDuration()) < 1e-9)
        out.append(video.size() - 1);
    return out;
}

int EditProject::clipIndexAt(double t) const
{
    const QVector<int> c = clipsAt(t);
    return c.isEmpty() ? -1 : c.last();
}

double EditProject::sourceTime(int i, double t) const
{
    const VideoClip &c = video.at(i);
    return std::clamp(c.in + (t - clipStart(i)) * c.speed, c.in, c.out);
}

int EditProject::indexOfVideo(const QString &id) const
{
    for (int i = 0; i < video.size(); ++i)
        if (video.at(i).id == id)
            return i;
    return -1;
}

int EditProject::indexOfText(const QString &id) const
{
    for (int i = 0; i < texts.size(); ++i)
        if (texts.at(i).id == id)
            return i;
    return -1;
}

int EditProject::indexOfAudio(const QString &id) const
{
    for (int i = 0; i < audio.size(); ++i)
        if (audio.at(i).id == id)
            return i;
    return -1;
}

QString EditProject::splitVideo(double t)
{
    const int i = clipIndexAt(t);
    if (i < 0)
        return {};
    VideoClip &a = video[i];
    const double local = t - clipStart(i);
    if (local < kMinClip || a.length() - local < kMinClip)
        return {};
    VideoClip b = a;
    b.id = newId();
    const double cut = a.in + local * a.speed;
    a.out = cut;
    b.in = cut;
    // La transition reste à la fin du second morceau ; la coupe est franche.
    a.transition.clear();
    video.insert(i + 1, b);
    return b.id;
}

QString EditProject::splitText(const QString &id, double t)
{
    const int i = indexOfText(id);
    if (i < 0)
        return {};
    TextClip &a = texts[i];
    if (t - a.start < kMinClip || a.end() - t < kMinClip)
        return {};
    TextClip b = a;
    b.id = newId();
    b.start = t;
    b.duration = a.end() - t;
    a.duration = t - a.start;
    texts.insert(i + 1, b);
    return b.id;
}

QString EditProject::splitSubtitle(const QString &id, double t)
{
    const int i = indexOfSubtitle(id);
    if (i < 0)
        return {};
    TextClip &a = subtitles[i];
    if (t - a.start < kMinClip || a.end() - t < kMinClip)
        return {};
    TextClip b = a;
    b.id = newId();
    b.start = t;
    b.duration = a.end() - t;
    a.duration = t - a.start;
    // Le texte est partagé au plus près de la coupe, à une frontière de mot.
    const QStringList words = a.text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (words.size() >= 2) {
        const double ratio = (t - a.start) / (a.duration + b.duration);
        const int cut = std::clamp(int(std::lround(words.size() * ratio)), 1, int(words.size()) - 1);
        a.text = words.mid(0, cut).join(' ');
        b.text = words.mid(cut).join(' ');
    }
    subtitles.insert(i + 1, b);
    return b.id;
}

int EditProject::indexOfSubtitle(const QString &id) const
{
    for (int i = 0; i < subtitles.size(); ++i)
        if (subtitles.at(i).id == id)
            return i;
    return -1;
}

TextClip EditProject::defaultSubtitleStyle()
{
    TextClip s;
    s.size = 5.5;
    s.bold = true;
    s.color = Qt::white;
    s.outline = 9;
    s.outlineColor = Qt::black;
    s.shadow = true;
    s.shadowColor = QColor(0, 0, 0, 140);
    s.shadowDistance = 5;
    s.position = QPointF(0.5, 0.86);
    s.animationIn = TextAnimation::None;
    s.animationOut = TextAnimation::None;
    s.animationDuration = 0.15;
    return s;
}

TextClip EditProject::styledSubtitle(int i) const
{
    const TextClip &cue = subtitles.at(i);
    TextClip t = subtitleStyle;
    t.id = cue.id;
    t.text = cue.text;
    t.start = cue.start;
    t.duration = cue.duration;
    t.loop = TextLoop::None;
    return t;
}

void EditProject::tidySubtitles()
{
    std::stable_sort(subtitles.begin(), subtitles.end(),
                     [](const TextClip &a, const TextClip &b) { return a.start < b.start; });
    for (int i = 0; i + 1 < subtitles.size(); ++i) {
        TextClip &a = subtitles[i];
        const TextClip &b = subtitles.at(i + 1);
        if (a.end() > b.start)
            a.duration = std::max(kMinClip, b.start - a.start);
    }
}

QString EditProject::splitAudio(const QString &id, double t)
{
    const int i = indexOfAudio(id);
    if (i < 0)
        return {};
    AudioClip &a = audio[i];
    if (t - a.start < kMinClip || a.end() - t < kMinClip)
        return {};
    AudioClip b = a;
    b.id = newId();
    const double cut = a.in + (t - a.start);
    b.start = t;
    b.in = cut;
    a.out = cut;
    a.fadeOut = 0;
    b.fadeIn = 0;
    audio.insert(i + 1, b);
    return b.id;
}

QVector<double> EditProject::snapPoints() const
{
    QVector<double> pts{0};
    for (int i = 0; i < video.size(); ++i) {
        pts.append(clipStart(i));
        pts.append(clipEnd(i));
    }
    for (const TextClip &t : texts) {
        pts.append(t.start);
        pts.append(t.end());
    }
    for (const AudioClip &a : audio) {
        pts.append(a.start);
        pts.append(a.end());
    }
    for (const TextClip &t : subtitles) {
        pts.append(t.start);
        pts.append(t.end());
    }
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end(), [](double a, double b) { return std::abs(a - b) < 1e-6; }),
              pts.end());
    return pts;
}

void EditProject::sanitize()
{
    if (!(fps >= 10 && fps <= 120))
        fps = 30;
    bool knownAspect = false;
    for (const AspectRatio &a : aspectRatios())
        knownAspect |= a.id == aspect;
    if (!knownAspect)
        aspect = QStringLiteral("16:9");

    for (VideoClip &c : video) {
        if (c.id.isEmpty())
            c.id = newId();
        c.speed = std::clamp(std::isfinite(c.speed) ? c.speed : 1.0, kMinSpeed, kMaxSpeed);
        c.volume = std::clamp(c.volume, 0.0, 2.0);
        c.zoom = std::clamp(c.zoom, 1.0, 3.0);
        c.transitionDuration = std::clamp(c.transitionDuration, 0.1, 5.0);
        if (!isKnownTransition(c.transition))
            c.transition = QStringLiteral("fade");
        c.effects.erase(std::remove_if(c.effects.begin(), c.effects.end(),
                                       [](const ClipEffect &e) { return !effectKind(e.id); }),
                        c.effects.end());
        for (ClipEffect &e : c.effects)
            e.amount = std::clamp(std::isfinite(e.amount) ? e.amount : 50.0, 0.0, 100.0);
        zoom::normalize(c.zoomKeys);
        if (c.kind == MediaKind::Image) {
            c.in = 0;
            c.out = std::clamp(c.out, kMinClip, 3600.0);
            c.hasAudio = false;
        } else {
            const double maxOut = c.sourceDuration > 0 ? c.sourceDuration : std::max(c.out, kMinClip);
            c.in = std::clamp(c.in, 0.0, std::max(0.0, maxOut - kMinClip));
            c.out = std::clamp(c.out, c.in + kMinClip, maxOut);
        }
    }
    auto sanitizeText = [](TextClip &t) {
        if (t.id.isEmpty())
            t.id = newId();
        t.start = std::max(0.0, t.start);
        t.duration = std::max(kMinClip, t.duration);
        t.size = std::clamp(t.size, 1.0, 40.0);
        t.outline = std::clamp(t.outline, 0.0, 30.0);
        t.letterSpacing = std::clamp(t.letterSpacing, -20.0, 100.0);
        t.shadowBlur = std::clamp(t.shadowBlur, 0.0, 100.0);
        t.shadowDistance = std::clamp(t.shadowDistance, 0.0, 50.0);
        t.glowSize = std::clamp(t.glowSize, 0.0, 100.0);
        t.animationDuration = std::clamp(t.animationDuration, 0.1, 5.0);
        t.position = QPointF(std::clamp(t.position.x(), 0.0, 1.0), std::clamp(t.position.y(), 0.0, 1.0));
    };
    for (TextClip &t : texts)
        sanitizeText(t);
    for (TextClip &t : subtitles)
        sanitizeText(t);
    sanitizeText(subtitleStyle);
    subtitleStyle.start = 0;
    subtitleStyle.duration = 3;
    tidySubtitles();
    for (AudioClip &a : audio) {
        if (a.id.isEmpty())
            a.id = newId();
        a.start = std::max(0.0, a.start);
        const double maxOut = a.sourceDuration > 0 ? a.sourceDuration : std::max(a.out, kMinClip);
        a.in = std::clamp(a.in, 0.0, std::max(0.0, maxOut - kMinClip));
        a.out = std::clamp(a.out, a.in + kMinClip, maxOut);
        a.volume = std::clamp(a.volume, 0.0, 2.0);
        a.fadeIn = std::clamp(a.fadeIn, 0.0, a.length() / 2);
        a.fadeOut = std::clamp(a.fadeOut, 0.0, a.length() / 2);
    }
}

QJsonObject EditProject::toJson() const
{
    QJsonArray v, t, a;
    for (const VideoClip &c : video)
        v.append(c.toJson());
    for (const TextClip &c : texts)
        t.append(c.toJson());
    for (const AudioClip &c : audio)
        a.append(c.toJson());
    QJsonObject o{{"format", "multitonic-edit"}, {"version", 1}, {"aspect", aspect}, {"fps", fps},
                  {"video", v},                  {"texts", t},   {"audio", a}};
    if (!subtitles.isEmpty()) {
        QJsonArray subs;
        for (const TextClip &c : subtitles)
            subs.append(QJsonObject{{"id", c.id}, {"text", c.text}, {"start", c.start}, {"duration", c.duration}});
        o.insert("subtitles", subs);
    }
    QJsonObject style = subtitleStyle.toJson();
    for (const char *k : {"id", "text", "start", "duration"})
        style.remove(QLatin1String(k));
    o.insert("subtitleStyle", style);
    return o;
}

EditProject EditProject::fromJson(const QJsonObject &o, QString *error)
{
    EditProject p;
    if (o.value("format").toString() != QLatin1String("multitonic-edit")) {
        if (error)
            *error = QObject::tr("Ce fichier n'est pas un projet de montage Multitonic.");
        return p;
    }
    p.aspect = o.value("aspect").toString(p.aspect);
    p.fps = o.value("fps").toDouble(30);
    for (const QJsonValue &v : o.value("video").toArray())
        p.video.append(VideoClip::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value("texts").toArray())
        p.texts.append(TextClip::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value("audio").toArray())
        p.audio.append(AudioClip::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value("subtitles").toArray()) {
        const QJsonObject c = v.toObject();
        TextClip t;
        t.id = c.value("id").toString();
        t.text = c.value("text").toString();
        t.start = c.value("start").toDouble();
        t.duration = c.value("duration").toDouble(2);
        p.subtitles.append(t);
    }
    if (o.contains("subtitleStyle"))
        p.subtitleStyle = TextClip::fromJson(o.value("subtitleStyle").toObject());
    p.sanitize();
    return p;
}

bool EditProject::operator==(const EditProject &o) const
{
    return toJson() == o.toJson();
}

} // namespace mt::editor
