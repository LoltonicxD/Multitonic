#include "tools/editor/ColorLut.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QSaveFile>
#include <QtConcurrent>

#include <cmath>
#include <algorithm>

namespace mt::editor {

namespace {
inline float clamp01(float v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}
} // namespace

bool CubeLut::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QObject::tr("Impossible d'ouvrir %1").arg(QFileInfo(path).fileName());
        return false;
    }
    if (f.size() > 64 * 1024 * 1024) {
        if (error)
            *error = QObject::tr("Fichier LUT trop volumineux");
        return false;
    }
    const bool ok = parse(f.readAll(), error);
    if (ok && m_title.isEmpty())
        m_title = QFileInfo(path).completeBaseName();
    return ok;
}

bool CubeLut::parse(const QByteArray &text, QString *error)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        m_size = 0;
        m_data.clear();
        return false;
    };
    m_size = 0;
    m_title.clear();
    m_data.clear();
    for (int i = 0; i < 3; ++i) {
        m_domainMin[i] = 0;
        m_domainMax[i] = 1;
    }
    qsizetype expected = -1;
    const QList<QByteArray> lines = text.split('\n');
    for (QByteArray line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const QList<QByteArray> parts = line.simplified().split(' ');
        const QByteArray key = parts.first().toUpper();
        if (key == "TITLE") {
            m_title = QString::fromUtf8(line.mid(5).trimmed()).remove('"');
        } else if (key == "LUT_3D_SIZE") {
            m_size = parts.value(1).toInt();
            if (m_size < 2 || m_size > 256)
                return fail(QObject::tr("Taille de LUT 3D invalide"));
            expected = qsizetype(m_size) * m_size * m_size * 3;
            m_data.reserve(expected);
        } else if (key == "LUT_1D_SIZE") {
            return fail(QObject::tr("Les LUT 1D ne sont pas prises en charge (LUT 3D uniquement)"));
        } else if (key == "DOMAIN_MIN" || key == "DOMAIN_MAX") {
            if (parts.size() < 4)
                return fail(QObject::tr("Ligne %1 invalide").arg(QString::fromLatin1(key)));
            float *dst = key == "DOMAIN_MIN" ? m_domainMin : m_domainMax;
            for (int i = 0; i < 3; ++i)
                dst[i] = parts[i + 1].toFloat();
        } else if ((key.at(0) >= '0' && key.at(0) <= '9') || key.at(0) == '-' || key.at(0) == '.') {
            if (expected < 0)
                return fail(QObject::tr("Données avant LUT_3D_SIZE"));
            if (parts.size() < 3)
                return fail(QObject::tr("Ligne de données incomplète"));
            for (int i = 0; i < 3; ++i) {
                bool ok = false;
                const float v = parts[i].toFloat(&ok);
                if (!ok)
                    return fail(QObject::tr("Valeur numérique invalide"));
                m_data.append(v);
            }
        }
        // Les autres mots-clés (LUT_IN_VIDEO_RANGE…) sont ignorés.
    }
    if (expected < 0)
        return fail(QObject::tr("LUT_3D_SIZE manquant"));
    if (m_data.size() != expected)
        return fail(QObject::tr("Nombre de valeurs incorrect (%1 au lieu de %2)").arg(m_data.size()).arg(expected));
    for (int i = 0; i < 3; ++i)
        if (m_domainMax[i] <= m_domainMin[i])
            return fail(QObject::tr("Domaine de LUT invalide"));
    return true;
}

QByteArray CubeLut::toCube() const
{
    QByteArray out;
    out.reserve(m_data.size() * 9 + 128);
    out += "# Généré par Multitonic\n";
    if (!m_title.isEmpty())
        out += "TITLE \"" + m_title.toUtf8().replace('"', '\'') + "\"\n";
    out += "LUT_3D_SIZE " + QByteArray::number(m_size) + "\n";
    out += "DOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n";
    for (qsizetype i = 0; i < m_data.size(); i += 3) {
        out += QByteArray::number(m_data[i], 'f', 6) + ' ' + QByteArray::number(m_data[i + 1], 'f', 6) + ' '
             + QByteArray::number(m_data[i + 2], 'f', 6) + '\n';
    }
    return out;
}

bool CubeLut::save(const QString &path) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(toCube());
    return f.commit();
}

Rgb CubeLut::sample(Rgb c) const
{
    if (!isValid())
        return c;
    const int n = m_size;
    const float in[3] = {c.r, c.g, c.b};
    int i0[3], i1[3];
    float t[3];
    for (int k = 0; k < 3; ++k) {
        const float v = clamp01((in[k] - m_domainMin[k]) / (m_domainMax[k] - m_domainMin[k])) * float(n - 1);
        i0[k] = std::min(int(v), n - 2);
        t[k] = v - float(i0[k]);
        i1[k] = i0[k] + 1;
    }
    auto at = [&](int r, int g, int b, int ch) { return m_data[((qsizetype(b) * n + g) * n + r) * 3 + ch]; };
    float out[3];
    for (int ch = 0; ch < 3; ++ch) {
        const float c000 = at(i0[0], i0[1], i0[2], ch), c100 = at(i1[0], i0[1], i0[2], ch);
        const float c010 = at(i0[0], i1[1], i0[2], ch), c110 = at(i1[0], i1[1], i0[2], ch);
        const float c001 = at(i0[0], i0[1], i1[2], ch), c101 = at(i1[0], i0[1], i1[2], ch);
        const float c011 = at(i0[0], i1[1], i1[2], ch), c111 = at(i1[0], i1[1], i1[2], ch);
        const float c00 = c000 + (c100 - c000) * t[0], c10 = c010 + (c110 - c010) * t[0];
        const float c01 = c001 + (c101 - c001) * t[0], c11 = c011 + (c111 - c011) * t[0];
        const float c0 = c00 + (c10 - c00) * t[1], c1 = c01 + (c11 - c01) * t[1];
        out[ch] = c0 + (c1 - c0) * t[2];
    }
    return {out[0], out[1], out[2]};
}

void CubeLut::applyTo(QImage &image) const
{
    if (!isValid() || image.isNull())
        return;
    if (image.format() != QImage::Format_RGBA8888 && image.format() != QImage::Format_RGBX8888
        && image.format() != QImage::Format_RGBA8888_Premultiplied)
        image.convertTo(QImage::Format_RGBX8888);

    // Index et poids précalculés pour les 256 valeurs d'un canal 8 bits (domaine 0–1).
    const int n = m_size;
    struct Axis
    {
        int i0[256];
        float t[256];
    };
    auto axis = std::make_shared<Axis>();
    for (int v = 0; v < 256; ++v) {
        const float f = v / 255.f * float(n - 1);
        axis->i0[v] = std::min(int(f), n - 2);
        axis->t[v] = f - float(axis->i0[v]);
    }
    const float *d = m_data.constData();
    const qsizetype strideG = qsizetype(n) * 3, strideB = qsizetype(n) * n * 3;
    const int width = image.width();
    uchar *bits = image.bits();
    const qsizetype bpl = image.bytesPerLine();

    // Des blocs de lignes plutôt que ligne par ligne, pour limiter le coût de répartition.
    QVector<QPair<int, int>> chunks;
    const int chunk = 16;
    for (int y = 0; y < image.height(); y += chunk)
        chunks.append({y, std::min(image.height(), y + chunk)});
    QtConcurrent::blockingMap(chunks, [=](const QPair<int, int> &range) {
        for (int y = range.first; y < range.second; ++y) {
            uchar *p = bits + bpl * y;
            for (int x = 0; x < width; ++x, p += 4) {
                const int r = p[0], g = p[1], b = p[2];
                const int ir = axis->i0[r], ig = axis->i0[g], ib = axis->i0[b];
                const float tr = axis->t[r], tg = axis->t[g], tb = axis->t[b];
                const float *base = d + ib * strideB + ig * strideG + ir * 3;
                for (int ch = 0; ch < 3; ++ch) {
                    const float *q = base + ch;
                    const float c00 = q[0] + (q[3] - q[0]) * tr;
                    const float c10 = q[strideG] + (q[strideG + 3] - q[strideG]) * tr;
                    const float c01 = q[strideB] + (q[strideB + 3] - q[strideB]) * tr;
                    const float c11 = q[strideB + strideG] + (q[strideB + strideG + 3] - q[strideB + strideG]) * tr;
                    const float c0 = c00 + (c10 - c00) * tg, c1 = c01 + (c11 - c01) * tg;
                    const float v = c0 + (c1 - c0) * tb;
                    p[ch] = uchar(v <= 0 ? 0 : (v >= 1 ? 255 : int(v * 255.f + 0.5f)));
                }
            }
        }
    });
}

CubeLut CubeLut::bake(const ColorProcessor &processor, int size, const QString &title)
{
    CubeLut lut;
    lut.m_size = std::clamp(size, 2, 129);
    lut.m_title = title;
    const int n = lut.m_size;
    lut.m_data.resize(qsizetype(n) * n * n * 3);
    float *out = lut.m_data.data();
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const Rgb c = processor.apply({r / float(n - 1), g / float(n - 1), b / float(n - 1)});
                *out++ = c.r;
                *out++ = c.g;
                *out++ = c.b;
            }
    return lut;
}

CubeLut CubeLut::identity(int size)
{
    return bake(ColorProcessor(ColorGrade{}), size);
}

std::shared_ptr<const CubeLut> CubeLut::cached(const QString &path)
{
    if (path.isEmpty())
        return {};
    static QMutex mutex;
    static QHash<QString, std::shared_ptr<const CubeLut>> cache;
    const QFileInfo fi(path);
    if (!fi.isFile())
        return {};
    const QString key = fi.absoluteFilePath() + '|' + QString::number(fi.lastModified().toMSecsSinceEpoch());
    QMutexLocker lock(&mutex);
    if (auto it = cache.constFind(key); it != cache.constEnd())
        return it.value();
    auto lut = std::make_shared<CubeLut>();
    if (!lut->load(path))
        lut.reset();
    if (cache.size() > 16)
        cache.clear();
    cache.insert(key, lut);
    return lut;
}

std::shared_ptr<const CubeLut> bakeGrade(const ColorGrade &grade, int size)
{
    const ColorProcessor processor(grade, CubeLut::cached(grade.lutPath));
    if (processor.isIdentity())
        return {};
    return std::make_shared<CubeLut>(CubeLut::bake(processor, size));
}

} // namespace mt::editor
