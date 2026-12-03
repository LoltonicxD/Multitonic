#include "tools/audio/AudioProject.h"

#include <QDataStream>
#include <QObject>
#include <QFile>
#include <QSaveFile>
#include <QUuid>

#include <iterator>

#include <algorithm>
#include <cmath>

namespace mt::audio {

namespace {

constexpr quint32 kMagic = 0x4D54415A; // "MTAZ"
constexpr quint32 kVersion = 1;

// Adapte le nombre de canaux d'un buffer à celui d'une piste.
Buffer conform(const Buffer &b, int channels)
{
    if (channels <= 0 || b.channels() == channels)
        return b;
    Buffer out = b;
    if (channels == 1)
        dsp::toMono(out);
    else
        dsp::toStereo(out);
    return out;
}

ChannelPtr share(Channel c)
{
    return std::make_shared<const Channel>(std::move(c));
}

} // namespace

// ---------------------------------------------------------------------------
// Track / Project
// ---------------------------------------------------------------------------

Buffer Track::extract(qint64 start, qint64 end, int rate) const
{
    Buffer b = Buffer::silence(rate, std::max(1, channelCount()), std::max<qint64>(0, end - start));
    const qint64 a = std::max(start, offset), z = std::min(end, this->end());
    if (z <= a)
        return b;
    for (int c = 0; c < channelCount(); ++c) {
        const Channel &src = *channels[size_t(c)];
        std::copy(src.begin() + (a - offset), src.begin() + (z - offset), b.ch[size_t(c)].begin() + (a - start));
    }
    return b;
}

void Track::setData(const Buffer &b)
{
    channels.clear();
    for (const Channel &c : b.ch)
        channels.push_back(share(c));
}

Buffer Track::toBuffer(int rate) const
{
    Buffer b;
    b.rate = rate;
    for (const ChannelPtr &c : channels)
        b.ch.push_back(*c);
    return b;
}

qint64 Project::length() const
{
    qint64 n = 0;
    for (const Track &t : tracks)
        n = std::max(n, t.end());
    return n;
}

Track *Project::find(const QString &id)
{
    for (Track &t : tracks)
        if (t.id == id)
            return &t;
    return nullptr;
}

int Project::indexOf(const QString &id) const
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == id)
            return int(i);
    return -1;
}

std::vector<int> Project::selectedTracks() const
{
    std::vector<int> out;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].selected)
            out.push_back(int(i));
    return out;
}

bool Project::anySolo() const
{
    return std::any_of(tracks.begin(), tracks.end(), [](const Track &t) { return t.solo; });
}

QString Project::newId()
{
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QColor Project::trackColor(int index)
{
    static const QColor colors[] = {QColor(0x2D, 0xD4, 0xBF), QColor(0x60, 0xA5, 0xFA), QColor(0xF4, 0x72, 0xB6),
                                    QColor(0xFB, 0xBF, 0x24), QColor(0xA7, 0x8B, 0xFA), QColor(0x34, 0xD3, 0x99),
                                    QColor(0xFB, 0x92, 0x3C), QColor(0xF8, 0x71, 0x71)};
    return colors[std::abs(index) % int(std::size(colors))];
}

// ---------------------------------------------------------------------------
// Édition
// ---------------------------------------------------------------------------

namespace edit {

Track makeTrack(const QString &name, const Buffer &b, int colorIndex)
{
    Track t;
    t.id = Project::newId();
    t.name = name;
    t.color = Project::trackColor(colorIndex);
    t.setData(b);
    if (t.channels.empty())
        t.channels.push_back(share({}));
    t.height = t.channelCount() > 1 ? 150 : 110;
    return t;
}

void removeRange(Track &t, qint64 start, qint64 end)
{
    if (end <= start)
        return;
    const qint64 len = t.length();
    const qint64 la = std::clamp<qint64>(start - t.offset, 0, len);
    const qint64 lb = std::clamp<qint64>(end - t.offset, 0, len);
    if (lb > la) {
        for (ChannelPtr &c : t.channels) {
            Channel n;
            n.reserve(size_t(len - (lb - la)));
            n.insert(n.end(), c->begin(), c->begin() + la);
            n.insert(n.end(), c->begin() + lb, c->end());
            c = share(std::move(n));
        }
    }
    if (end <= t.offset)
        t.offset -= end - start;
    else if (start < t.offset)
        t.offset = start;
}

void insert(Track &t, qint64 at, const Buffer &input)
{
    if (input.isEmpty())
        return;
    if (t.length() == 0) {
        t.setData(t.channels.empty() ? input : conform(input, t.channelCount()));
        t.offset = std::max<qint64>(0, at);
        return;
    }
    const Buffer b = conform(input, t.channelCount());
    const qint64 len = t.length();
    const qint64 local = at - t.offset;
    for (int c = 0; c < t.channelCount(); ++c) {
        const Channel &old = *t.channels[size_t(c)];
        const Channel &add = b.ch[size_t(c)];
        Channel n;
        n.reserve(old.size() + add.size() + size_t(std::abs(local) > len ? std::abs(local) : 0));
        if (local < 0) {
            n.insert(n.end(), add.begin(), add.end());
            n.resize(n.size() + size_t(-local), 0.f);
            n.insert(n.end(), old.begin(), old.end());
        } else if (local > len) {
            n = old;
            n.resize(size_t(local), 0.f);
            n.insert(n.end(), add.begin(), add.end());
        } else {
            n.insert(n.end(), old.begin(), old.begin() + local);
            n.insert(n.end(), add.begin(), add.end());
            n.insert(n.end(), old.begin() + local, old.end());
        }
        t.channels[size_t(c)] = share(std::move(n));
    }
    if (local < 0)
        t.offset = at;
}

void replace(Track &t, qint64 start, qint64 end, const Buffer &b)
{
    removeRange(t, start, end);
    insert(t, start, b);
}

void silenceRange(Track &t, qint64 start, qint64 end)
{
    const qint64 len = t.length();
    const qint64 la = std::clamp<qint64>(start - t.offset, 0, len);
    const qint64 lb = std::clamp<qint64>(end - t.offset, 0, len);
    if (lb <= la)
        return;
    for (ChannelPtr &c : t.channels) {
        Channel n = *c;
        std::fill(n.begin() + la, n.begin() + lb, 0.f);
        c = share(std::move(n));
    }
}

void trim(Track &t, qint64 start, qint64 end)
{
    const qint64 len = t.length();
    const qint64 la = std::clamp<qint64>(start - t.offset, 0, len);
    const qint64 lb = std::clamp<qint64>(end - t.offset, 0, len);
    for (ChannelPtr &c : t.channels)
        c = share(Channel(c->begin() + la, c->begin() + std::max(la, lb)));
    t.offset += la;
}

void trimLeadingSilence(Track &t, float threshold)
{
    const qint64 len = t.length();
    qint64 first = len;
    for (const ChannelPtr &c : t.channels)
        for (qint64 i = 0; i < first; ++i)
            if (std::abs((*c)[size_t(i)]) > threshold) {
                first = i;
                break;
            }
    if (first > 0 && first < len)
        trim(t, t.offset + first, t.end());
}

Clipboard copy(const Project &p, qint64 start, qint64 end)
{
    Clipboard clip;
    clip.rate = p.rate;
    if (end <= start)
        return clip;
    for (int i : p.selectedTracks())
        clip.tracks.push_back(p.tracks[size_t(i)].extract(start, end, p.rate));
    return clip;
}

void cut(Project &p, qint64 start, qint64 end, Clipboard *clip)
{
    if (clip)
        *clip = copy(p, start, end);
    remove(p, start, end);
}

void remove(Project &p, qint64 start, qint64 end)
{
    for (int i : p.selectedTracks())
        removeRange(p.tracks[size_t(i)], start, end);
    // Les marqueurs suivent le son qui recule.
    const qint64 len = end - start;
    for (Label &l : p.labels) {
        auto shift = [&](qint64 x) { return x >= end ? x - len : (x > start ? start : x); };
        l.start = shift(l.start);
        l.end = shift(l.end);
    }
}

void silence(Project &p, qint64 start, qint64 end)
{
    for (int i : p.selectedTracks())
        silenceRange(p.tracks[size_t(i)], start, end);
}

void trim(Project &p, qint64 start, qint64 end)
{
    if (end <= start)
        return;
    for (int i : p.selectedTracks())
        trim(p.tracks[size_t(i)], start, end);
}

qint64 paste(Project &p, qint64 at, qint64 replaceEnd, const Clipboard &clip)
{
    if (clip.isEmpty())
        return 0;
    std::vector<int> targets = p.selectedTracks();
    for (size_t i = 0; i < clip.tracks.size(); ++i) {
        Buffer b = clip.tracks[i];
        if (clip.rate != p.rate)
            b = dsp::convertRate(b, p.rate);
        if (i < targets.size()) {
            Track &t = p.tracks[size_t(targets[i])];
            if (replaceEnd > at)
                removeRange(t, at, replaceEnd);
            insert(t, at, b);
        } else {
            Track t = makeTrack(QObject::tr("Collage"), b, int(p.tracks.size()));
            t.offset = at;
            p.tracks.push_back(std::move(t));
        }
    }
    return clip.rate != p.rate ? qint64(std::llround(double(clip.length()) * p.rate / clip.rate)) : clip.length();
}

void duplicate(Project &p, qint64 start, qint64 end)
{
    if (end <= start)
        return;
    std::vector<Track> added;
    for (int i : p.selectedTracks()) {
        const Track &src = p.tracks[size_t(i)];
        const qint64 a = std::max(start, src.offset), z = std::min(end, src.end());
        if (z <= a)
            continue;
        Track t = makeTrack(src.name + QObject::tr(" (copie)"), src.extract(a, z, p.rate), int(p.tracks.size() + added.size()));
        t.offset = a;
        t.gainDb = src.gainDb;
        t.pan = src.pan;
        t.selected = false;
        added.push_back(std::move(t));
    }
    for (Track &t : added)
        p.tracks.push_back(std::move(t));
}

void splitToNewTrack(Project &p, qint64 start, qint64 end)
{
    const std::vector<int> sel = p.selectedTracks();
    duplicate(p, start, end);
    for (int i : sel)
        silenceRange(p.tracks[size_t(i)], start, end);
}

void insertSilence(Project &p, qint64 at, qint64 frames)
{
    if (frames <= 0)
        return;
    std::vector<int> sel = p.selectedTracks();
    if (sel.empty()) {
        p.tracks.push_back(makeTrack(QObject::tr("Silence"), Buffer::silence(p.rate, 1, frames), int(p.tracks.size())));
        p.tracks.back().offset = at;
        return;
    }
    for (int i : sel) {
        Track &t = p.tracks[size_t(i)];
        insert(t, at, Buffer::silence(p.rate, std::max(1, t.channelCount()), frames));
    }
}

void apply(Project &p, qint64 start, qint64 end, const Processor &fn)
{
    for (int i : p.selectedTracks()) {
        Track &t = p.tracks[size_t(i)];
        const qint64 a = std::max(start, t.offset), z = std::min(end, t.end());
        if (z <= a)
            continue;
        const Buffer out = fn(t.extract(a, z, p.rate));
        if (out.channels() != t.channelCount()) { // ex. passage en stéréo : toute la piste suit
            Buffer whole = t.toBuffer(p.rate);
            if (out.channels() > whole.channels())
                dsp::toStereo(whole);
            else
                dsp::toMono(whole);
            t.setData(whole);
        }
        if (out.frames() == z - a) {
            // Même longueur : on remplace en place, sans déplacer la suite.
            for (int c = 0; c < t.channelCount(); ++c) {
                Channel n = *t.channels[size_t(c)];
                std::copy(out.ch[size_t(c)].begin(), out.ch[size_t(c)].end(), n.begin() + (a - t.offset));
                t.channels[size_t(c)] = share(std::move(n));
            }
        } else {
            replace(t, a, z, out);
        }
    }
}

Buffer mix(const Project &p, qint64 start, qint64 end, bool selectedOnly, int channels)
{
    Buffer out = Buffer::silence(p.rate, channels, std::max<qint64>(0, end - start));
    const bool solo = p.anySolo();
    for (const Track &t : p.tracks) {
        if ((selectedOnly && !t.selected) || t.mute || (solo && !t.solo))
            continue;
        Buffer b = t.extract(start, end, p.rate);
        if (std::abs(t.gainDb) > 1e-6)
            dsp::gain(b, t.gainDb);
        if (channels == 2) {
            if (std::abs(t.pan) > 1e-6)
                dsp::pan(b, t.pan);
            else
                dsp::toStereo(b);
        } else {
            dsp::toMono(b);
        }
        for (int c = 0; c < channels; ++c)
            for (size_t i = 0; i < out.ch[size_t(c)].size(); ++i)
                out.ch[size_t(c)][i] += b.ch[size_t(c)][i];
    }
    return out;
}

void mixAndRender(Project &p)
{
    std::vector<int> sel = p.selectedTracks();
    if (sel.empty())
        return;
    qint64 start = p.tracks[size_t(sel.front())].offset, end = 0;
    for (int i : sel) {
        start = std::min(start, p.tracks[size_t(i)].offset);
        end = std::max(end, p.tracks[size_t(i)].end());
    }
    Buffer b = mix(p, start, end, true, 2);
    Track t = makeTrack(QObject::tr("Mixage"), b, sel.front());
    t.offset = start;
    for (auto it = sel.rbegin(); it != sel.rend(); ++it)
        p.tracks.erase(p.tracks.begin() + *it);
    p.tracks.insert(p.tracks.begin() + std::min<size_t>(size_t(sel.front()), p.tracks.size()), std::move(t));
}

void splitStereo(Project &p)
{
    std::vector<int> sel = p.selectedTracks();
    for (auto it = sel.rbegin(); it != sel.rend(); ++it) {
        Track &src = p.tracks[size_t(*it)];
        if (src.channelCount() < 2)
            continue;
        Track left = src, right = src;
        left.id = Project::newId();
        right.id = Project::newId();
        left.channels = {src.channels[0]};
        right.channels = {src.channels[1]};
        left.name = src.name + QObject::tr(" (G)");
        right.name = src.name + QObject::tr(" (D)");
        left.pan = -1;
        right.pan = 1;
        left.height = right.height = 110;
        right.color = Project::trackColor(*it + 1);
        p.tracks[size_t(*it)] = std::move(left);
        p.tracks.insert(p.tracks.begin() + *it + 1, std::move(right));
    }
}

void makeStereo(Project &p)
{
    std::vector<int> sel = p.selectedTracks();
    if (sel.size() != 2)
        return;
    Track &a = p.tracks[size_t(sel[0])];
    const Track &b = p.tracks[size_t(sel[1])];
    if (a.channelCount() != 1 || b.channelCount() != 1)
        return;
    const qint64 start = std::min(a.offset, b.offset), end = std::max(a.end(), b.end());
    Buffer l = a.extract(start, end, p.rate), r = b.extract(start, end, p.rate);
    Buffer st;
    st.rate = p.rate;
    st.ch = {l.ch[0], r.ch[0]};
    a.setData(st);
    a.offset = start;
    a.pan = 0;
    a.height = 150;
    p.tracks.erase(p.tracks.begin() + sel[1]);
}

void convertToMono(Project &p)
{
    for (int i : p.selectedTracks()) {
        Track &t = p.tracks[size_t(i)];
        if (t.channelCount() < 2)
            continue;
        Buffer b = t.toBuffer(p.rate);
        dsp::toMono(b);
        t.setData(b);
        t.height = 110;
    }
}

void resampleProject(Project &p, int newRate)
{
    if (newRate == p.rate || newRate <= 0)
        return;
    const double r = double(newRate) / p.rate;
    for (Track &t : p.tracks) {
        if (t.length() > 0)
            t.setData(dsp::convertRate(t.toBuffer(p.rate), newRate));
        t.offset = qint64(std::llround(double(t.offset) * r));
    }
    for (Label &l : p.labels) {
        l.start = qint64(std::llround(double(l.start) * r));
        l.end = qint64(std::llround(double(l.end) * r));
    }
    p.rate = newRate;
}

} // namespace edit

QString formatTime(double seconds, int decimals)
{
    seconds = std::max(0.0, seconds);
    const double scale = std::pow(10.0, decimals);
    const qint64 total = qint64(std::llround(seconds * scale));
    const qint64 whole = total / qint64(scale);
    const qint64 frac = total % qint64(scale);
    const qint64 h = whole / 3600, m = (whole % 3600) / 60, s = whole % 60;
    QString out = h > 0 ? QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'))
                        : QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
    if (decimals > 0)
        out += QStringLiteral(".%1").arg(frac, decimals, 10, QChar('0'));
    return out;
}

double parseTime(const QString &text)
{
    const QStringList parts = text.trimmed().replace(',', '.').split(':');
    if (parts.isEmpty() || parts.size() > 3)
        return -1;
    double total = 0;
    for (const QString &p : parts) {
        bool ok = false;
        const double v = p.toDouble(&ok);
        if (!ok || v < 0)
            return -1;
        total = total * 60 + v;
    }
    return total;
}

// ---------------------------------------------------------------------------
// Fichier projet
// ---------------------------------------------------------------------------

bool saveProject(const Project &p, const QString &path, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_0);
    s << kMagic << kVersion << qint32(p.rate) << quint32(p.tracks.size());
    for (const Track &t : p.tracks) {
        s << t.id << t.name << t.offset << t.gainDb << t.pan << t.mute << t.solo << t.selected << qint32(t.view)
          << t.color << qint32(t.height) << quint32(t.channels.size());
        for (const ChannelPtr &c : t.channels) {
            s << qint64(c->size());
            s.writeRawData(reinterpret_cast<const char *>(c->data()), int(c->size() * sizeof(float)));
        }
    }
    s << quint32(p.labels.size());
    for (const Label &l : p.labels)
        s << l.start << l.end << l.text;
    if (s.status() != QDataStream::Ok || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool loadProject(Project &out, const QString &path, QString *error)
{
    QFile f(path);
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (!f.open(QIODevice::ReadOnly))
        return fail(f.errorString());
    QDataStream s(&f);
    s.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0, version = 0, count = 0;
    qint32 rate = 0;
    s >> magic >> version;
    if (magic != kMagic || version > kVersion)
        return fail(QObject::tr("Ce fichier n'est pas un projet audio Multitonic."));
    s >> rate >> count;
    Project p;
    p.rate = rate;
    for (quint32 i = 0; i < count && s.status() == QDataStream::Ok; ++i) {
        Track t;
        qint32 view = 0, height = 0;
        quint32 nch = 0;
        s >> t.id >> t.name >> t.offset >> t.gainDb >> t.pan >> t.mute >> t.solo >> t.selected >> view >> t.color >> height >> nch;
        t.view = Track::View(std::clamp(view, 0, 2));
        t.height = height;
        for (quint32 c = 0; c < nch && c < 2; ++c) {
            qint64 n = 0;
            s >> n;
            if (n < 0 || n > (qint64(1) << 33))
                return fail(QObject::tr("Projet audio endommagé."));
            Channel data(static_cast<size_t>(n));
            if (s.readRawData(reinterpret_cast<char *>(data.data()), int(n * qint64(sizeof(float)))) != n * qint64(sizeof(float)))
                return fail(QObject::tr("Projet audio incomplet."));
            t.channels.push_back(share(std::move(data)));
        }
        p.tracks.push_back(std::move(t));
    }
    quint32 labels = 0;
    s >> labels;
    for (quint32 i = 0; i < labels && s.status() == QDataStream::Ok; ++i) {
        Label l;
        s >> l.start >> l.end >> l.text;
        p.labels.push_back(l);
    }
    if (s.status() != QDataStream::Ok || p.rate <= 0)
        return fail(QObject::tr("Projet audio endommagé."));
    out = std::move(p);
    return true;
}

} // namespace mt::audio
