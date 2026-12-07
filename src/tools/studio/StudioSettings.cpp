#include "tools/studio/StudioSettings.h"

#include "core/SecretStore.h"
#include "tools/studio/OutputArgs.h"

#include <QDateTime>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace mt::studio {

namespace {

const char *kKey = "studio/settings";

template <typename T>
T get(const QVariantMap &m, const char *key, const T &fallback)
{
    const auto it = m.constFind(QString::fromLatin1(key));
    if (it == m.cend() || !it->isValid())
        return fallback;
    return it->value<T>();
}

QString defaultRecordFolder()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();
    return QDir(dir).filePath(QStringLiteral("Multitonic Studio"));
}

} // namespace

QVariantMap EncoderSettings::toMap() const
{
    return {{"encoder", encoder},         {"rateControl", rateControl}, {"bitrate", bitrateKbps},
            {"maxBitrate", maxBitrateKbps}, {"quality", quality},       {"keyframe", keyframeSec},
            {"preset", preset},           {"profile", profile},         {"tune", tune},
            {"bframes", bframes},         {"psycho", psychoVisual},     {"custom", customOptions}};
}

EncoderSettings EncoderSettings::fromMap(const QVariantMap &m)
{
    EncoderSettings e;
    e.encoder = get(m, "encoder", e.encoder);
    e.rateControl = get(m, "rateControl", e.rateControl);
    e.bitrateKbps = get(m, "bitrate", e.bitrateKbps);
    e.maxBitrateKbps = get(m, "maxBitrate", e.maxBitrateKbps);
    e.quality = get(m, "quality", e.quality);
    e.keyframeSec = get(m, "keyframe", e.keyframeSec);
    e.preset = get(m, "preset", e.preset);
    e.profile = get(m, "profile", e.profile);
    e.tune = get(m, "tune", e.tune);
    e.bframes = get(m, "bframes", e.bframes);
    e.psychoVisual = get(m, "psycho", e.psychoVisual);
    e.customOptions = get(m, "custom", e.customOptions);
    return e;
}

StudioSettings StudioSettings::defaults()
{
    StudioSettings s;
    s.record.folder = defaultRecordFolder();
    s.record.video.rateControl = QStringLiteral("CRF");
    s.record.video.quality = 20;
    s.record.video.bitrateKbps = 12000;
    s.record.video.preset = QString();
    for (const HotkeyAction &a : hotkeyActions())
        if (!a.defaultSequence.isEmpty())
            s.hotkeys.insert(a.id, a.defaultSequence);
    return s;
}

QVariantMap StudioSettings::toMap() const
{
    QVariantMap m;
    m["general"] = QVariantMap{{"confirmStartStream", general.confirmStartStream},
                               {"confirmStopStream", general.confirmStopStream},
                               {"confirmStopRecord", general.confirmStopRecord},
                               {"recordWhenStreaming", general.recordWhenStreaming},
                               {"keepRecording", general.keepRecordingWhenStreamStops},
                               {"snapping", general.snapping},
                               {"snapDistance", general.snapDistance},
                               {"swapScenes", general.swapScenesAfterTransition},
                               {"duplicateScene", general.duplicateSceneOnStudio},
                               {"safeAreas", general.showSafeAreas}};
    m["stream"] = QVariantMap{{"service", stream.service},   {"server", stream.server},
                              {"key", stream.key},           {"useAuth", stream.useAuth},
                              {"username", stream.username}, {"password", stream.password},
                              {"video", stream.video.toMap()}, {"audioBitrate", stream.audioBitrate},
                              {"audioTrack", stream.audioTrack},
                              {"primaryEnabled", stream.primaryEnabled}};
    {
        QVariantList dests;
        for (const StreamDestination &d : stream.extraDestinations)
            dests.append(d.toMap());
        auto st = m["stream"].toMap();
        st["destinations"] = dests;
        m["stream"] = st;
    }
    m["record"] = QVariantMap{{"folder", record.folder},
                              {"format", record.format},
                              {"pattern", record.filenamePattern},
                              {"sameAsStream", record.sameAsStream},
                              {"video", record.video.toMap()},
                              {"audioEncoder", record.audioEncoder},
                              {"audioBitrate", record.audioBitrate},
                              {"tracks", record.tracksMask},
                              {"remux", record.remuxToMp4},
                              {"replay", record.replayBuffer},
                              {"replaySeconds", record.replaySeconds}};
    m["video"] = QVariantMap{{"baseW", video.base.width()},     {"baseH", video.base.height()},
                             {"outW", video.output.width()},    {"outH", video.output.height()},
                             {"scale", video.scaleFilter},      {"fpsNum", video.fpsNum},
                             {"fpsDen", video.fpsDen},          {"colorFormat", video.colorFormat},
                             {"colorSpace", video.colorSpace},  {"colorRange", video.colorRange}};
    m["audio"] = QVariantMap{{"rate", audio.sampleRate}, {"channels", audio.channels},
                             {"desktop1", audio.desktop1}, {"desktop2", audio.desktop2},
                             {"mic1", audio.mic1},       {"mic2", audio.mic2},
                             {"mic3", audio.mic3},       {"monitor", audio.monitorDevice},
                             {"decay", audio.meterDecay}, {"peakHold", audio.peakHold}};
    m["advanced"] = QVariantMap{{"reconnect", advanced.autoReconnect},   {"retryDelay", advanced.retryDelaySec},
                                {"maxRetries", advanced.maxRetries},     {"previewFps", advanced.previewFps},
                                {"screenshots", advanced.screenshotFolder}, {"nodelay", advanced.lowLatencyTcp}};
    QVariantMap keys;
    for (auto it = hotkeys.cbegin(); it != hotkeys.cend(); ++it)
        keys.insert(it.key(), it.value());
    m["hotkeys"] = keys;
    return m;
}

StudioSettings StudioSettings::fromMap(const QVariantMap &m)
{
    StudioSettings s = defaults();
    const QVariantMap g = m.value("general").toMap();
    s.general.confirmStartStream = get(g, "confirmStartStream", s.general.confirmStartStream);
    s.general.confirmStopStream = get(g, "confirmStopStream", s.general.confirmStopStream);
    s.general.confirmStopRecord = get(g, "confirmStopRecord", s.general.confirmStopRecord);
    s.general.recordWhenStreaming = get(g, "recordWhenStreaming", s.general.recordWhenStreaming);
    s.general.keepRecordingWhenStreamStops = get(g, "keepRecording", s.general.keepRecordingWhenStreamStops);
    s.general.snapping = get(g, "snapping", s.general.snapping);
    s.general.snapDistance = get(g, "snapDistance", s.general.snapDistance);
    s.general.swapScenesAfterTransition = get(g, "swapScenes", s.general.swapScenesAfterTransition);
    s.general.duplicateSceneOnStudio = get(g, "duplicateScene", s.general.duplicateSceneOnStudio);
    s.general.showSafeAreas = get(g, "safeAreas", s.general.showSafeAreas);

    const QVariantMap st = m.value("stream").toMap();
    s.stream.service = get(st, "service", s.stream.service);
    s.stream.server = get(st, "server", s.stream.server);
    s.stream.key = get(st, "key", s.stream.key);
    s.stream.useAuth = get(st, "useAuth", s.stream.useAuth);
    s.stream.username = get(st, "username", s.stream.username);
    s.stream.password = get(st, "password", s.stream.password);
    if (st.contains("video"))
        s.stream.video = EncoderSettings::fromMap(st.value("video").toMap());
    s.stream.audioBitrate = get(st, "audioBitrate", s.stream.audioBitrate);
    s.stream.audioTrack = qBound(1, get(st, "audioTrack", s.stream.audioTrack), kAudioTracks);
    s.stream.primaryEnabled = get(st, "primaryEnabled", s.stream.primaryEnabled);
    // Clés éventuellement chiffrées par save() (sans effet sur une valeur en clair).
    s.stream.key = secrets::unprotect(s.stream.key);
    s.stream.password = secrets::unprotect(s.stream.password);
    for (const QVariant &d : st.value("destinations").toList())
        s.stream.extraDestinations.append(StreamDestination::fromMap(d.toMap()));

    const QVariantMap r = m.value("record").toMap();
    s.record.folder = get(r, "folder", s.record.folder);
    if (s.record.folder.isEmpty())
        s.record.folder = defaultRecordFolder();
    s.record.format = get(r, "format", s.record.format);
    s.record.filenamePattern = get(r, "pattern", s.record.filenamePattern);
    s.record.sameAsStream = get(r, "sameAsStream", s.record.sameAsStream);
    if (r.contains("video"))
        s.record.video = EncoderSettings::fromMap(r.value("video").toMap());
    s.record.audioEncoder = get(r, "audioEncoder", s.record.audioEncoder);
    s.record.audioBitrate = get(r, "audioBitrate", s.record.audioBitrate);
    s.record.tracksMask = get(r, "tracks", s.record.tracksMask) & ((1 << kAudioTracks) - 1);
    if (s.record.tracksMask == 0)
        s.record.tracksMask = 1;
    s.record.remuxToMp4 = get(r, "remux", s.record.remuxToMp4);
    s.record.replayBuffer = get(r, "replay", s.record.replayBuffer);
    s.record.replaySeconds = qBound(5, get(r, "replaySeconds", s.record.replaySeconds), 600);

    const QVariantMap v = m.value("video").toMap();
    s.video.base = QSize(get(v, "baseW", s.video.base.width()), get(v, "baseH", s.video.base.height()));
    s.video.output = QSize(get(v, "outW", s.video.output.width()), get(v, "outH", s.video.output.height()));
    if (s.video.base.width() < 16 || s.video.base.height() < 16)
        s.video.base = QSize(1920, 1080);
    if (s.video.output.width() < 16 || s.video.output.height() < 16)
        s.video.output = s.video.base;
    s.video.scaleFilter = get(v, "scale", s.video.scaleFilter);
    s.video.fpsNum = qMax(1, get(v, "fpsNum", s.video.fpsNum));
    s.video.fpsDen = qMax(1, get(v, "fpsDen", s.video.fpsDen));
    s.video.colorFormat = get(v, "colorFormat", s.video.colorFormat);
    s.video.colorSpace = get(v, "colorSpace", s.video.colorSpace);
    s.video.colorRange = get(v, "colorRange", s.video.colorRange);

    const QVariantMap a = m.value("audio").toMap();
    s.audio.sampleRate = get(a, "rate", s.audio.sampleRate);
    if (s.audio.sampleRate != 44100 && s.audio.sampleRate != 48000)
        s.audio.sampleRate = 48000;
    s.audio.channels = get(a, "channels", s.audio.channels) == 1 ? 1 : 2;
    s.audio.desktop1 = get(a, "desktop1", s.audio.desktop1);
    s.audio.desktop2 = get(a, "desktop2", s.audio.desktop2);
    s.audio.mic1 = get(a, "mic1", s.audio.mic1);
    s.audio.mic2 = get(a, "mic2", s.audio.mic2);
    s.audio.mic3 = get(a, "mic3", s.audio.mic3);
    s.audio.monitorDevice = get(a, "monitor", s.audio.monitorDevice);
    s.audio.meterDecay = get(a, "decay", s.audio.meterDecay);
    s.audio.peakHold = get(a, "peakHold", s.audio.peakHold);

    const QVariantMap adv = m.value("advanced").toMap();
    s.advanced.autoReconnect = get(adv, "reconnect", s.advanced.autoReconnect);
    s.advanced.retryDelaySec = qBound(1, get(adv, "retryDelay", s.advanced.retryDelaySec), 120);
    s.advanced.maxRetries = qBound(0, get(adv, "maxRetries", s.advanced.maxRetries), 1000);
    s.advanced.previewFps = qBound(5, get(adv, "previewFps", s.advanced.previewFps), 60);
    s.advanced.screenshotFolder = get(adv, "screenshots", s.advanced.screenshotFolder);
    s.advanced.lowLatencyTcp = get(adv, "nodelay", s.advanced.lowLatencyTcp);

    if (m.contains("hotkeys")) {
        s.hotkeys.clear();
        const QVariantMap keys = m.value("hotkeys").toMap();
        for (auto it = keys.cbegin(); it != keys.cend(); ++it)
            s.hotkeys.insert(it.key(), it.value().toString());
    }
    return s;
}

StudioSettings StudioSettings::load()
{
    const QVariant v = QSettings().value(kKey);
    if (!v.isValid())
        return defaults();
    return fromMap(v.toMap());
}

void StudioSettings::save() const
{
    // Clés de flux et mots de passe chiffrés sur le disque (DPAPI sous Windows).
    QVariantMap m = toMap();
    QVariantMap st = m.value("stream").toMap();
    st["key"] = secrets::protect(stream.key);
    st["password"] = secrets::protect(stream.password);
    QVariantList dests;
    for (const StreamDestination &d : stream.extraDestinations) {
        QVariantMap dm = d.toMap();
        dm["key"] = secrets::protect(d.key);
        dm["password"] = secrets::protect(d.password);
        dests.append(dm);
    }
    st["destinations"] = dests;
    m["stream"] = st;
    QSettings().setValue(kKey, m);
}

// ---------------------------------------------------------------------------

QString StreamDestination::displayName() const
{
    if (!name.trimmed().isEmpty())
        return name.trimmed();
    if (const StreamService *svc = findService(service))
        return svc->name;
    return service;
}

QVariantMap StreamDestination::toMap() const
{
    return {{"name", name},       {"enabled", enabled},   {"service", service},
            {"server", server},   {"key", key},           {"useAuth", useAuth},
            {"username", username}, {"password", password}};
}

StreamDestination StreamDestination::fromMap(const QVariantMap &m)
{
    StreamDestination d;
    d.name = get(m, "name", d.name);
    d.enabled = get(m, "enabled", d.enabled);
    d.service = get(m, "service", d.service);
    d.server = get(m, "server", d.server);
    d.key = secrets::unprotect(get(m, "key", d.key));
    d.useAuth = get(m, "useAuth", d.useAuth);
    d.username = get(m, "username", d.username);
    d.password = secrets::unprotect(get(m, "password", d.password));
    return d;
}

StreamDestination StreamSettings::primary() const
{
    StreamDestination d;
    d.enabled = primaryEnabled;
    d.service = service;
    d.server = server;
    d.key = key;
    d.useAuth = useAuth;
    d.username = username;
    d.password = password;
    return d;
}

QList<StreamDestination> StreamSettings::activeDestinations() const
{
    QList<StreamDestination> out;
    if (primaryEnabled)
        out.append(primary());
    for (const StreamDestination &d : extraDestinations)
        if (d.enabled)
            out.append(d);
    return out;
}

QList<HotkeyAction> hotkeyActions()
{
    return {
        {QStringLiteral("stream"), QObject::tr("Démarrer / arrêter la diffusion"), QString()},
        {QStringLiteral("record"), QObject::tr("Démarrer / arrêter l'enregistrement"), QStringLiteral("Ctrl+Shift+R")},
        {QStringLiteral("pause"), QObject::tr("Mettre en pause / reprendre l'enregistrement"), QString()},
        {QStringLiteral("transition"), QObject::tr("Transition (mode studio)"), QStringLiteral("Ctrl+T")},
        {QStringLiteral("studio"), QObject::tr("Activer / désactiver le mode studio"), QString()},
        {QStringLiteral("screenshot"), QObject::tr("Capture d'écran du programme"), QStringLiteral("Ctrl+Shift+S")},
        {QStringLiteral("replay"), QObject::tr("Enregistrer la relecture"), QString()},
        {QStringLiteral("muteMic"), QObject::tr("Couper / rétablir le micro"), QString()},
        {QStringLiteral("muteDesktop"), QObject::tr("Couper / rétablir l'audio du bureau"), QString()},
    };
}

QList<QSize> commonResolutions()
{
    return {{3840, 2160}, {2560, 1440}, {1920, 1080}, {1600, 900}, {1280, 720}, {1080, 1920},
            {1080, 1080}, {960, 540},   {854, 480},   {640, 360}};
}

QList<FpsPreset> commonFps()
{
    return {{24, 1, QStringLiteral("24")},           {25, 1, QStringLiteral("25 PAL")},
            {30000, 1001, QStringLiteral("29.97")},  {30, 1, QStringLiteral("30")},
            {48, 1, QStringLiteral("48")},           {50, 1, QStringLiteral("50 PAL")},
            {60000, 1001, QStringLiteral("59.94")},  {60, 1, QStringLiteral("60")},
            {120, 1, QStringLiteral("120")},         {144, 1, QStringLiteral("144")}};
}

QString formatFilename(const QString &pattern, const QDateTime &when)
{
    QString out = pattern.isEmpty() ? QStringLiteral("%Y-%m-%d %H-%M-%S") : pattern;
    out.replace(QLatin1String("%CCYY"), when.toString(QStringLiteral("yyyy")));
    out.replace(QLatin1String("%Y"), when.toString(QStringLiteral("yyyy")));
    out.replace(QLatin1String("%m"), when.toString(QStringLiteral("MM")));
    out.replace(QLatin1String("%d"), when.toString(QStringLiteral("dd")));
    out.replace(QLatin1String("%H"), when.toString(QStringLiteral("HH")));
    out.replace(QLatin1String("%M"), when.toString(QStringLiteral("mm")));
    out.replace(QLatin1String("%S"), when.toString(QStringLiteral("ss")));
    // Caractères interdits dans un nom de fichier Windows.
    for (const QChar c : QStringLiteral("<>:\"/\\|?*"))
        out.replace(c, QLatin1Char('-'));
    out = out.trimmed();
    return out.isEmpty() ? when.toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")) : out;
}

} // namespace mt::studio
