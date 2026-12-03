#include "tools/studio/StudioModel.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <cmath>

namespace mt::studio {

namespace {

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

struct GlobalSlot
{
    const char *id;
    const char *type;
    QString name;
    QString AudioSettings::*field;
};

QList<GlobalSlot> globalSlots()
{
    return {{"global_desktop1", "audio_out", QObject::tr("Audio du bureau"), &AudioSettings::desktop1},
            {"global_desktop2", "audio_out", QObject::tr("Audio du bureau 2"), &AudioSettings::desktop2},
            {"global_mic1", "audio_in", QObject::tr("Micro/Aux"), &AudioSettings::mic1},
            {"global_mic2", "audio_in", QObject::tr("Micro/Aux 2"), &AudioSettings::mic2},
            {"global_mic3", "audio_in", QObject::tr("Micro/Aux 3"), &AudioSettings::mic3}};
}

} // namespace

StudioModel::StudioModel(QObject *parent) : QObject(parent)
{
    m_render = new RenderThread(this);
    m_publishTimer.setSingleShot(true);
    m_publishTimer.setInterval(0);
    connect(&m_publishTimer, &QTimer::timeout, this, &StudioModel::publish);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1500);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { save(); });
    m_finishTimer.setSingleShot(true);
    connect(&m_finishTimer, &QTimer::timeout, this, &StudioModel::finishTransition);
    m_state = std::make_shared<RenderState>();
}

StudioModel::~StudioModel()
{
    if (m_saveTimer.isActive())
        save();
    m_render->stopRendering();
    m_render->setState(std::make_shared<RenderState>());
    m_state.reset();
    // Arrêt synchrone des captures (les processus FFmpeg ne doivent pas survivre).
    for (const auto &s : std::as_const(m_sources))
        s->stop();
    m_sources.clear();
}

QString StudioModel::defaultCollectionPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("studio/scenes.json"));
}

std::shared_ptr<Source> StudioModel::makeSource(const QString &type, const QString &id, const QString &name,
                                                const QVariantMap &settings, bool global)
{
    Source *raw = Source::create(type, id);
    if (!raw)
        return nullptr;
    std::shared_ptr<Source> src(raw, [](Source *s) {
        // Destruction toujours dans le fil de l'interface, même si le rendu lâche la dernière référence.
        QMetaObject::invokeMethod(s, [s] {
            s->stop();
            delete s;
        }, Qt::QueuedConnection);
    });
    if (!name.isEmpty())
        src->setName(name);
    src->setGlobal(global);
    const QString sid = src->id();
    connect(raw, &Source::renamed, this, [this, sid] {
        emit sourceChanged(sid);
        scheduleSave();
    });
    connect(raw, &Source::settingsChanged, this, [this, sid] {
        schedulePublish();
        emit sourceChanged(sid);
        scheduleSave();
    });
    connect(raw, &Source::filtersChanged, this, [this] {
        schedulePublish();
        scheduleSave();
    });
    connect(raw, &Source::audioParamsChanged, this, [this] { scheduleSave(); });
    connect(raw, &Source::statusChanged, this, [this, sid] { emit sourceChanged(sid); });
    connect(raw, &Source::sizeChanged, this, [this, sid, raw](const QSize &size) {
        // Première image d'une source ajoutée : on l'ajuste au canevas si elle déborde.
        for (Scene &sc : m_scenes)
            for (SceneItem &it : sc.items)
                if (it.sourceId == sid && it.transform.pos == QPointF(-1e9, -1e9)) {
                    ItemTransform t;
                    // Captures et vidéos remplissent le canevas (comme une capture de jeu en
                    // 720p dans un canevas 1080p) ; les autres sources ne sont réduites que si elles débordent.
                    static const QStringList fill{"display", "window", "game", "camera", "media"};
                    const bool grow = fill.contains(raw->type());
                    if (grow || size.width() > m_canvas.width() || size.height() > m_canvas.height()) {
                        const double k = std::min(double(m_canvas.width()) / size.width(),
                                                  double(m_canvas.height()) / size.height());
                        t.scale = QSizeF(k, k);
                        t.pos = QPointF((m_canvas.width() - size.width() * k) / 2,
                                        (m_canvas.height() - size.height() * k) / 2);
                    }
                    it.transform = t;
                    emit sceneItemsChanged(sc.id);
                    schedulePublish();
                    scheduleSave();
                }
        emit sourceChanged(sid);
    });
    return src;
}

bool StudioModel::load(const QString &path)
{
    m_path = path.isEmpty() ? defaultCollectionPath() : path;
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) {
        createDefaultCollection();
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        createDefaultCollection();
        return false;
    }
    fromMap(doc.object().toVariantMap());
    if (m_scenes.isEmpty())
        createDefaultCollection();
    return true;
}

bool StudioModel::save(const QString &path) const
{
    const QString target = path.isEmpty() ? (m_path.isEmpty() ? defaultCollectionPath() : m_path) : path;
    QDir().mkpath(QFileInfo(target).absolutePath());
    QSaveFile f(target);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument::fromVariant(toMap()).toJson(QJsonDocument::Indented));
    return f.commit();
}

QVariantMap StudioModel::toMap() const
{
    QVariantList scenes, sources;
    for (const Scene &s : m_scenes)
        scenes.append(s.toMap());
    for (const auto &s : m_sources)
        sources.append(s->toMap());
    return {{"version", 1},
            {"scenes", scenes},
            {"sources", sources},
            {"program", m_program},
            {"preview", m_preview},
            {"studioMode", m_studioMode},
            {"transition", m_transition.toMap()}};
}

void StudioModel::fromMap(const QVariantMap &m)
{
    m_loading = true;
    for (const auto &s : std::as_const(m_sources))
        s->stop();
    m_sources.clear();
    m_scenes.clear();
    for (const QVariant &v : m.value("sources").toList()) {
        const QVariantMap sm = v.toMap();
        auto src = makeSource(sm.value("type").toString(), sm.value("id").toString(), sm.value("name").toString(),
                              sm.value("settings").toMap(), sm.value("global").toBool());
        if (!src)
            continue;
        QList<FilterInstance> vf;
        for (const QVariant &f : sm.value("filters").toList())
            vf.append(FilterInstance::fromMap(f.toMap()));
        src->setVideoFilters(vf);
        src->setAudioParams(AudioParams::fromMap(sm.value("audio").toMap()));
        src->setSettings(sm.value("settings").toMap()); // démarre la capture
        m_sources.insert(src->id(), src);
    }
    for (const QVariant &v : m.value("scenes").toList()) {
        Scene s = Scene::fromMap(v.toMap());
        // Éléments orphelins (source disparue) ignorés.
        for (int i = s.items.size() - 1; i >= 0; --i)
            if (!m_sources.contains(s.items.at(i).sourceId))
                s.items.removeAt(i);
        m_scenes.append(s);
    }
    m_transition = TransitionSpec::fromMap(m.value("transition").toMap());
    m_program = m.value("program").toString();
    m_preview = m.value("preview").toString();
    if (!scene(m_program) && !m_scenes.isEmpty())
        m_program = m_scenes.first().id;
    if (!scene(m_preview))
        m_preview = m_program;
    m_studioMode = m.value("studioMode", false).toBool();
    m_loading = false;
    emit scenesChanged();
    emit sourcesChanged();
    emit programChanged(m_program);
    emit previewChanged(m_preview);
    emit studioModeChanged(m_studioMode);
    emit transitionChanged();
    publish();
}

void StudioModel::createDefaultCollection()
{
    m_scenes.clear();
    Scene s;
    s.id = newId();
    s.name = tr("Scène");
    m_scenes.append(s);
    m_program = m_preview = s.id;
    emit scenesChanged();
    emit programChanged(m_program);
    emit previewChanged(m_preview);
    publish();
    scheduleSave();
}

void StudioModel::setCanvasSize(const QSize &size)
{
    if (!size.isValid() || size == m_canvas)
        return;
    m_canvas = size;
    Source::setCanvasSize(size);
    publish();
}

void StudioModel::applyAudioDevices(const AudioSettings &audio)
{
    bool changed = false;
    for (const GlobalSlot &slot : globalSlots()) {
        const QString id = QString::fromLatin1(slot.id);
        const QString device = audio.*(slot.field);
        auto existing = m_sources.value(id);
        if (device == QLatin1String("disabled") || device.isEmpty()) {
            if (existing) {
                existing->stop();
                m_sources.remove(id);
                changed = true;
            }
            continue;
        }
        if (!existing) {
            auto src = makeSource(QString::fromLatin1(slot.type), id, slot.name, {}, true);
            if (!src)
                continue;
            src->setSettings({{"device", device}});
            m_sources.insert(id, src);
            changed = true;
        } else if (existing->settings().value("device").toString() != device) {
            existing->setSettings({{"device", device}});
        }
    }
    if (changed) {
        emit sourcesChanged();
        scheduleSave();
    }
}

QList<std::shared_ptr<Source>> StudioModel::globalSources() const
{
    QList<std::shared_ptr<Source>> out;
    for (const GlobalSlot &slot : globalSlots())
        if (auto s = m_sources.value(QString::fromLatin1(slot.id)))
            out.append(s);
    return out;
}

// ---------------------------------------------------------------------------
// Scènes
// ---------------------------------------------------------------------------
const Scene *StudioModel::scene(const QString &id) const
{
    for (const Scene &s : m_scenes)
        if (s.id == id)
            return &s;
    return nullptr;
}

Scene *StudioModel::sceneMut(const QString &id)
{
    for (Scene &s : m_scenes)
        if (s.id == id)
            return &s;
    return nullptr;
}

QString StudioModel::uniqueSceneName(const QString &base) const
{
    auto taken = [this](const QString &n) {
        for (const Scene &s : m_scenes)
            if (s.name == n)
                return true;
        return false;
    };
    if (!taken(base))
        return base;
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1 %2").arg(base).arg(i);
        if (!taken(n))
            return n;
    }
}

QString StudioModel::addScene(const QString &name)
{
    Scene s;
    s.id = newId();
    s.name = name.trimmed().isEmpty() ? uniqueSceneName(tr("Scène")) : uniqueSceneName(name.trimmed());
    m_scenes.append(s);
    emit scenesChanged();
    if (m_studioMode)
        m_preview = s.id;
    else if (m_program.isEmpty())
        m_program = m_preview = s.id;
    selectScene(s.id);
    scheduleSave();
    return s.id;
}

QString StudioModel::duplicateScene(const QString &id)
{
    const Scene *src = scene(id);
    if (!src)
        return {};
    Scene copy = *src;
    copy.id = newId();
    copy.name = uniqueSceneName(src->name);
    for (SceneItem &it : copy.items)
        it.id = newId();
    int at = 0;
    while (at < m_scenes.size() && m_scenes.at(at).id != id)
        ++at;
    m_scenes.insert(at + 1, copy);
    emit scenesChanged();
    scheduleSave();
    publish();
    return copy.id;
}

void StudioModel::removeScene(const QString &id)
{
    if (m_scenes.size() <= 1)
        return;
    int idx = -1;
    for (int i = 0; i < m_scenes.size(); ++i)
        if (m_scenes.at(i).id == id)
            idx = i;
    if (idx < 0)
        return;
    m_scenes.removeAt(idx);
    // Les sources « scène » qui pointaient vers elle disparaissent aussi.
    for (Scene &s : m_scenes)
        for (int i = s.items.size() - 1; i >= 0; --i) {
            const auto src = m_sources.value(s.items.at(i).sourceId);
            if (src && src->type() == QLatin1String("scene") && src->settings().value("scene").toString() == id)
                s.items.removeAt(i);
        }
    const QString fallback = m_scenes.at(qMin(idx, m_scenes.size() - 1)).id;
    if (m_program == id) {
        m_program = fallback;
        emit programChanged(m_program);
    }
    if (m_preview == id) {
        m_preview = fallback;
        emit previewChanged(m_preview);
    }
    if (m_transitioning && (m_transFrom == id || m_transTo == id))
        finishTransition();
    sweepUnusedSources();
    emit scenesChanged();
    publish();
    scheduleSave();
}

void StudioModel::renameScene(const QString &id, const QString &name)
{
    Scene *s = sceneMut(id);
    if (!s || name.trimmed().isEmpty() || s->name == name.trimmed())
        return;
    s->name = uniqueSceneName(name.trimmed());
    emit scenesChanged();
    scheduleSave();
}

void StudioModel::moveScene(const QString &id, int delta)
{
    for (int i = 0; i < m_scenes.size(); ++i)
        if (m_scenes.at(i).id == id) {
            const int j = qBound(0, i + delta, m_scenes.size() - 1);
            if (j != i) {
                m_scenes.move(i, j);
                emit scenesChanged();
                scheduleSave();
            }
            return;
        }
}

void StudioModel::selectScene(const QString &id)
{
    if (!scene(id))
        return;
    if (m_studioMode) {
        if (m_preview != id) {
            m_preview = id;
            m_selectedItem.clear();
            emit previewChanged(id);
            emit selectionChanged({});
            publish();
            scheduleSave();
        }
    } else {
        if (m_program != id || m_transitioning) {
            m_selectedItem.clear();
            emit selectionChanged({});
            transitionTo(id, m_transition);
        }
    }
}

// ---------------------------------------------------------------------------
// Mode studio et transitions
// ---------------------------------------------------------------------------
void StudioModel::setStudioMode(bool on)
{
    if (on == m_studioMode)
        return;
    if (m_transitioning)
        finishTransition();
    m_studioMode = on;
    m_preview = m_program;
    emit previewChanged(m_preview);
    emit studioModeChanged(on);
    publish();
    scheduleSave();
}

void StudioModel::setTransition(const TransitionSpec &spec)
{
    m_transition = spec;
    emit transitionChanged();
    scheduleSave();
}

void StudioModel::transitionTo(const QString &sceneId, const TransitionSpec &spec)
{
    if (!scene(sceneId))
        return;
    if (m_transitioning)
        finishTransition();
    if (sceneId == m_program)
        return;
    if (spec.type == QLatin1String("cut") || spec.durationMs <= 0) {
        const QString old = m_program;
        m_program = sceneId;
        if (m_studioMode && swapAfterTransition) {
            m_preview = old;
            emit previewChanged(m_preview);
        }
        emit programChanged(m_program);
        publish();
        scheduleSave();
        return;
    }
    m_transitioning = true;
    m_transFrom = m_program;
    m_transTo = sceneId;
    m_activeSpec = spec;
    m_transStart = nowNs();
    m_manual = -1;
    m_finishTimer.start(spec.durationMs + 20);
    emit transitionStateChanged(true);
    publish();
}

void StudioModel::transitionPreviewToProgram()
{
    transitionPreviewToProgram(m_transition);
}

void StudioModel::transitionPreviewToProgram(const TransitionSpec &spec)
{
    if (!m_studioMode)
        return;
    if (m_preview == m_program) {
        return;
    }
    transitionTo(m_preview, spec);
}

void StudioModel::setManualProgress(double p)
{
    if (!m_studioMode)
        return;
    p = qBound(0.0, p, 1.0);
    if (!m_transitioning) {
        if (p <= 0.0 || m_preview == m_program)
            return;
        m_transitioning = true;
        m_transFrom = m_program;
        m_transTo = m_preview;
        m_activeSpec = m_transition;
        if (m_activeSpec.type == QLatin1String("cut"))
            m_activeSpec.type = QStringLiteral("fade");
        m_transStart = nowNs();
        emit transitionStateChanged(true);
    }
    m_finishTimer.stop();
    m_manual = p;
    if (p >= 1.0) {
        finishTransition();
        return;
    }
    publish();
}

void StudioModel::finishTransition()
{
    if (!m_transitioning)
        return;
    m_finishTimer.stop();
    m_transitioning = false;
    m_manual = -1;
    const QString old = m_transFrom;
    m_program = m_transTo;
    if (m_studioMode && swapAfterTransition && scene(old)) {
        m_preview = old;
        emit previewChanged(m_preview);
    }
    emit programChanged(m_program);
    emit transitionStateChanged(false);
    publish();
    scheduleSave();
}

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------
std::shared_ptr<Source> StudioModel::source(const QString &id) const
{
    return m_sources.value(id);
}

QList<std::shared_ptr<Source>> StudioModel::allSources() const
{
    QList<std::shared_ptr<Source>> list = m_sources.values();
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) {
        if (a->isGlobal() != b->isGlobal())
            return a->isGlobal();
        return a->name().localeAwareCompare(b->name()) < 0;
    });
    return list;
}

QString StudioModel::uniqueSourceName(const QString &base) const
{
    auto taken = [this](const QString &n) {
        for (const auto &s : m_sources)
            if (s->name() == n)
                return true;
        return false;
    };
    if (!taken(base))
        return base;
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1 %2").arg(base).arg(i);
        if (!taken(n))
            return n;
    }
}

QString StudioModel::addSource(const QString &sceneId, const QString &type, const QString &name,
                               const QVariantMap &settings)
{
    Scene *s = sceneMut(sceneId);
    if (!s)
        return {};
    const SourceTypeInfo *info = findSourceType(type);
    auto src = makeSource(type, QString(), uniqueSourceName(name.isEmpty() ? (info ? info->label : type) : name),
                          settings, false);
    if (!src)
        return {};
    m_sources.insert(src->id(), src);
    SceneItem item;
    item.id = newId();
    item.sourceId = src->id();
    // Position marquée « à ajuster » : fixée à la première image (cf. sizeChanged).
    item.transform.pos = QPointF(-1e9, -1e9);
    if (type == QLatin1String("scene") || !src->hasVideo())
        item.transform = ItemTransform();
    s->items.append(item);
    src->setSettings(settings); // démarre la capture
    m_selectedItem = item.id;
    emit sourcesChanged();
    emit sceneItemsChanged(sceneId);
    emit selectionChanged(item.id);
    publish();
    scheduleSave();
    return item.id;
}

QString StudioModel::addExistingSource(const QString &sceneId, const QString &sourceId)
{
    Scene *s = sceneMut(sceneId);
    auto src = m_sources.value(sourceId);
    if (!s || !src || src->isGlobal())
        return {};
    if (src->type() == QLatin1String("scene") && src->settings().value("scene").toString() == sceneId)
        return {};
    SceneItem item;
    item.id = newId();
    item.sourceId = sourceId;
    // Reprend la transformation d'une autre occurrence de la source, s'il y en a une.
    for (const Scene &other : m_scenes)
        for (const SceneItem &it : other.items)
            if (it.sourceId == sourceId)
                item.transform = it.transform;
    s->items.append(item);
    m_selectedItem = item.id;
    emit sceneItemsChanged(sceneId);
    emit selectionChanged(item.id);
    publish();
    scheduleSave();
    return item.id;
}

void StudioModel::renameSource(const QString &id, const QString &name)
{
    auto s = m_sources.value(id);
    if (!s || name.trimmed().isEmpty())
        return;
    s->setName(name.trimmed());
    for (const Scene &sc : m_scenes)
        emit sceneItemsChanged(sc.id);
}

void StudioModel::setSourceSettings(const QString &id, const QVariantMap &settings)
{
    if (auto s = m_sources.value(id))
        s->setSettings(settings);
}

void StudioModel::setSourceVideoFilters(const QString &id, const QList<FilterInstance> &filters)
{
    if (auto s = m_sources.value(id))
        s->setVideoFilters(filters);
}

void StudioModel::setSourceAudio(const QString &id, const AudioParams &params)
{
    if (auto s = m_sources.value(id))
        s->setAudioParams(params);
}

int StudioModel::referenceCount(const QString &sourceId) const
{
    int n = 0;
    for (const Scene &s : m_scenes)
        for (const SceneItem &it : s.items)
            n += it.sourceId == sourceId;
    return n;
}

SceneOptions StudioModel::sceneOptions(const QString &excludeId) const
{
    SceneOptions o;
    for (const Scene &s : m_scenes)
        if (s.id != excludeId)
            o.append({s.name, s.id});
    return o;
}

void StudioModel::sweepUnusedSources()
{
    bool changed = false;
    for (auto it = m_sources.begin(); it != m_sources.end();) {
        if (!it.value()->isGlobal() && referenceCount(it.key()) == 0) {
            it.value()->stop();
            it = m_sources.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        emit sourcesChanged();
}

// ---------------------------------------------------------------------------
// Éléments
// ---------------------------------------------------------------------------
const SceneItem *StudioModel::item(const QString &sceneId, const QString &itemId) const
{
    const Scene *s = scene(sceneId);
    return s ? s->item(itemId) : nullptr;
}

void StudioModel::removeItem(const QString &sceneId, const QString &itemId)
{
    Scene *s = sceneMut(sceneId);
    if (!s)
        return;
    const int i = s->indexOfItem(itemId);
    if (i < 0)
        return;
    s->items.removeAt(i);
    if (m_selectedItem == itemId) {
        m_selectedItem.clear();
        emit selectionChanged({});
    }
    sweepUnusedSources();
    emit sceneItemsChanged(sceneId);
    publish();
    scheduleSave();
}

void StudioModel::setItemVisible(const QString &sceneId, const QString &itemId, bool visible)
{
    Scene *s = sceneMut(sceneId);
    SceneItem *it = s ? s->item(itemId) : nullptr;
    if (!it || it->visible == visible)
        return;
    it->visible = visible;
    emit sceneItemsChanged(sceneId);
    publish();
    scheduleSave();
}

void StudioModel::setItemLocked(const QString &sceneId, const QString &itemId, bool locked)
{
    Scene *s = sceneMut(sceneId);
    SceneItem *it = s ? s->item(itemId) : nullptr;
    if (!it || it->locked == locked)
        return;
    it->locked = locked;
    emit sceneItemsChanged(sceneId);
    scheduleSave();
}

void StudioModel::setItemTransform(const QString &sceneId, const QString &itemId, const ItemTransform &t)
{
    Scene *s = sceneMut(sceneId);
    SceneItem *it = s ? s->item(itemId) : nullptr;
    if (!it || it->transform == t)
        return;
    it->transform = t;
    emit sceneItemsChanged(sceneId);
    publish();
    scheduleSave();
}

void StudioModel::setItemBlend(const QString &sceneId, const QString &itemId, const QString &blend, bool smooth)
{
    Scene *s = sceneMut(sceneId);
    SceneItem *it = s ? s->item(itemId) : nullptr;
    if (!it)
        return;
    it->blend = blend;
    it->smooth = smooth;
    emit sceneItemsChanged(sceneId);
    publish();
    scheduleSave();
}

void StudioModel::moveItem(const QString &sceneId, const QString &itemId, int delta)
{
    Scene *s = sceneMut(sceneId);
    if (!s)
        return;
    const int i = s->indexOfItem(itemId);
    if (i < 0)
        return;
    const int j = qBound(0, i + delta, s->items.size() - 1);
    if (i == j)
        return;
    s->items.move(i, j);
    emit sceneItemsChanged(sceneId);
    publish();
    scheduleSave();
}

QString StudioModel::duplicateItem(const QString &sceneId, const QString &itemId)
{
    Scene *s = sceneMut(sceneId);
    const SceneItem *it = s ? s->item(itemId) : nullptr;
    if (!it)
        return {};
    auto src = m_sources.value(it->sourceId);
    if (!src)
        return {};
    // Copie indépendante de la source (comme « Dupliquer » d'OBS).
    auto copy = makeSource(src->type(), QString(), uniqueSourceName(src->name()), src->settings(), false);
    if (!copy)
        return {};
    copy->setVideoFilters(src->videoFilters());
    copy->setAudioParams(src->audio());
    m_sources.insert(copy->id(), copy);
    SceneItem dup = *it;
    dup.id = newId();
    dup.sourceId = copy->id();
    dup.transform.pos += QPointF(40, 40);
    s->items.insert(s->indexOfItem(itemId) + 1, dup);
    copy->setSettings(src->settings());
    m_selectedItem = dup.id;
    emit sourcesChanged();
    emit sceneItemsChanged(sceneId);
    emit selectionChanged(dup.id);
    publish();
    scheduleSave();
    return dup.id;
}

QSize StudioModel::itemSourceSize(const SceneItem &item) const
{
    auto src = m_sources.value(item.sourceId);
    if (!src)
        return {};
    if (src->type() == QLatin1String("scene"))
        return m_canvas;
    return src->size();
}

void StudioModel::fitItem(const QString &sceneId, const QString &itemId, bool stretch)
{
    const SceneItem *it = item(sceneId, itemId);
    if (!it)
        return;
    const QSize size = itemSourceSize(*it);
    if (!size.isValid())
        return;
    ItemTransform t = it->transform;
    t.rotation = 0;
    t.boundsType = BoundsType::None;
    const double cw = qMax(1, size.width() - t.cropLeft - t.cropRight);
    const double ch = qMax(1, size.height() - t.cropTop - t.cropBottom);
    if (stretch) {
        t.scale = QSizeF(m_canvas.width() / cw, m_canvas.height() / ch);
        t.pos = QPointF(0, 0);
    } else {
        const double k = std::min(m_canvas.width() / cw, m_canvas.height() / ch);
        t.scale = QSizeF(k, k);
        t.pos = QPointF((m_canvas.width() - cw * k) / 2, (m_canvas.height() - ch * k) / 2);
    }
    setItemTransform(sceneId, itemId, t);
}

void StudioModel::centerItem(const QString &sceneId, const QString &itemId, Qt::Orientations o)
{
    const SceneItem *it = item(sceneId, itemId);
    if (!it)
        return;
    const ItemGeometry g = computeGeometry(it->transform, itemSourceSize(*it));
    ItemTransform t = it->transform;
    if (o & Qt::Horizontal)
        t.pos.setX((m_canvas.width() - g.box.width()) / 2);
    if (o & Qt::Vertical)
        t.pos.setY((m_canvas.height() - g.box.height()) / 2);
    setItemTransform(sceneId, itemId, t);
}

void StudioModel::resetItemTransform(const QString &sceneId, const QString &itemId)
{
    setItemTransform(sceneId, itemId, ItemTransform());
}

void StudioModel::setSelectedItem(const QString &itemId)
{
    if (m_selectedItem == itemId)
        return;
    m_selectedItem = itemId;
    emit selectionChanged(itemId);
}

void StudioModel::collectReferenced(const QString &sceneId, QSet<QString> &out, int depth) const
{
    const Scene *s = scene(sceneId);
    if (!s || depth > 4)
        return;
    for (const SceneItem &it : s->items) {
        if (!it.visible)
            continue;
        out.insert(it.sourceId);
        auto src = m_sources.value(it.sourceId);
        if (src && src->type() == QLatin1String("scene"))
            collectReferenced(src->settings().value("scene").toString(), out, depth + 1);
    }
}

QSet<QString> StudioModel::activeAudioSources() const
{
    QSet<QString> out;
    for (const auto &s : m_sources)
        if (s->isGlobal())
            out.insert(s->id());
    collectReferenced(m_program, out, 0);
    if (m_transitioning) {
        collectReferenced(m_transFrom, out, 0);
        collectReferenced(m_transTo, out, 0);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Publication
// ---------------------------------------------------------------------------
void StudioModel::schedulePublish()
{
    if (!m_loading && !m_publishTimer.isActive())
        m_publishTimer.start();
}

void StudioModel::publish()
{
    if (m_loading)
        return;
    auto st = std::make_shared<RenderState>();
    st->canvas = m_canvas;
    for (const Scene &s : m_scenes) {
        RenderScene rs;
        for (const SceneItem &it : s.items) {
            if (!it.visible)
                continue;
            auto src = m_sources.value(it.sourceId);
            if (!src || !src->hasVideo())
                continue;
            RenderItem ri;
            ri.source = src;
            ri.itemId = it.id;
            ri.transform = it.transform;
            if (ri.transform.pos == QPointF(-1e9, -1e9))
                ri.transform.pos = QPointF(0, 0);
            ri.blend = it.blend;
            ri.smooth = it.smooth;
            ri.filters = src->videoFilters();
            if (src->type() == QLatin1String("scene"))
                ri.nestedScene = src->settings().value("scene").toString();
            rs.items.append(ri);
        }
        st->scenes.insert(s.id, rs);
    }
    st->program = m_program;
    st->preview = m_preview;
    st->studioMode = m_studioMode;
    st->transitioning = m_transitioning;
    st->from = m_transFrom;
    st->to = m_transTo;
    st->spec = m_activeSpec;
    st->transitionStartNs = m_transStart;
    st->manualProgress = m_manual;
    m_state = st;
    m_render->setState(st);
}

void StudioModel::scheduleSave()
{
    if (m_autoSave && !m_loading)
        m_saveTimer.start();
}

} // namespace mt::studio
