#include "tools/photo/ProjectFile.h"

#include "core/FFmpeg.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>

#include <cmath>

namespace mt::photo::io {

namespace {

constexpr quint32 kMagic = 0x4D545048; // « MTPH »
constexpr quint32 kVersion = 1;

QString tr(const char *s)
{
    return QCoreApplication::translate("Photo", s);
}

QString hex(const QColor &c)
{
    return c.isValid() ? c.name(QColor::HexArgb) : QString();
}

QColor color(const QJsonValue &v, const QColor &def = QColor())
{
    const QString s = v.toString();
    return s.isEmpty() ? def : QColor(s);
}

QJsonObject paramsToJson(const QVariantMap &m)
{
    return QJsonObject::fromVariantMap(m);
}

QJsonArray stopsToJson(const QGradientStops &stops)
{
    QJsonArray a;
    for (const auto &s : stops)
        a.append(QJsonArray{s.first, hex(s.second)});
    return a;
}

QGradientStops stopsFromJson(const QJsonArray &a)
{
    QGradientStops s;
    for (const QJsonValue &v : a) {
        const QJsonArray p = v.toArray();
        s << QGradientStop(p.at(0).toDouble(), color(p.at(1), Qt::black));
    }
    if (s.isEmpty())
        s = {{0.0, Qt::black}, {1.0, Qt::white}};
    return s;
}

QByteArray png(const QImage &img)
{
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    QImageWriter w(&buf, "png");
    w.setCompression(1); // rapide : le projet est déjà compressé par blocs PNG
    w.write(img);
    return bytes;
}

struct Blobs
{
    QVector<QPair<QString, QByteArray>> list;
    QString add(const QString &key, const QImage &img)
    {
        list << qMakePair(key, png(img));
        return key;
    }
};

QJsonObject layerToJson(const Layer &l, Blobs &blobs)
{
    QJsonObject o;
    o["id"] = l.id;
    o["name"] = l.name;
    o["type"] = layerTypeKey(l.type);
    o["visible"] = l.visible;
    o["locked"] = l.locked;
    o["lockAlpha"] = l.lockAlpha;
    o["lockPosition"] = l.lockPosition;
    o["opacity"] = l.opacity;
    o["fillOpacity"] = l.fillOpacity;
    o["blend"] = blendModeKey(l.blend);
    o["clipped"] = l.clipped;
    if (l.tag.isValid())
        o["tag"] = hex(l.tag);
    if (l.hasMask()) {
        o["mask"] = blobs.add("mask:" + l.id, l.mask);
        o["maskEnabled"] = l.maskEnabled;
    }
    switch (l.type) {
    case LayerType::Pixel:
        if (!l.image.isNull())
            o["image"] = blobs.add("img:" + l.id, l.image);
        o["x"] = l.offset.x();
        o["y"] = l.offset.y();
        break;
    case LayerType::Text: {
        const TextData &t = l.text;
        o["text"] = QJsonObject{{"text", t.text}, {"family", t.family}, {"size", t.size}, {"bold", t.bold},
                                {"italic", t.italic}, {"underline", t.underline}, {"strikeout", t.strikeout},
                                {"allCaps", t.allCaps}, {"color", hex(t.color)}, {"align", t.align},
                                {"letterSpacing", t.letterSpacing}, {"lineHeight", t.lineHeight}, {"x", t.pos.x()},
                                {"y", t.pos.y()}, {"boxWidth", t.boxWidth}, {"rotation", t.rotation},
                                {"antialias", t.antialias}};
        break;
    }
    case LayerType::Shape: {
        const ShapeData &s = l.shape;
        o["shape"] = QJsonObject{{"kind", int(s.kind)}, {"x", s.rect.x()}, {"y", s.rect.y()}, {"w", s.rect.width()},
                                 {"h", s.rect.height()}, {"radius", s.radius}, {"sides", s.sides},
                                 {"innerRatio", s.innerRatio}, {"rotation", s.rotation}, {"fill", s.fill},
                                 {"fillColor", hex(s.fillColor)}, {"stroke", s.stroke}, {"strokeColor", hex(s.strokeColor)},
                                 {"strokeWidth", s.strokeWidth}, {"dash", s.dash}};
        break;
    }
    case LayerType::Fill: {
        const FillData &f = l.fill;
        o["fill"] = QJsonObject{{"kind", int(f.kind)}, {"color", hex(f.color)}, {"stops", stopsToJson(f.gradient.stops)},
                                {"gradientKind", int(f.gradient.kind)}, {"reverse", f.gradient.reverse},
                                {"angle", f.angle}, {"scale", f.scale}, {"color2", hex(f.color2)},
                                {"patternSize", f.patternSize}};
        break;
    }
    case LayerType::Adjustment:
        o["adjustment"] = QJsonObject{{"kind", l.adjustment.kind}, {"params", paramsToJson(l.adjustment.params)}};
        break;
    case LayerType::Group: {
        QJsonArray children;
        for (const Layer &c : l.children)
            children.append(layerToJson(c, blobs));
        o["children"] = children;
        o["expanded"] = l.expanded;
        break;
    }
    }
    if (l.style.any() || std::any_of(std::begin(l.style.params), std::end(l.style.params), [](const QVariantMap &m) { return !m.isEmpty(); })) {
        QJsonObject st;
        for (int i = 0; i < int(Effect::Count); ++i) {
            if (l.style.params[i].isEmpty() && !l.style.on[i])
                continue;
            st[effectKey(Effect(i))] = QJsonObject{{"on", l.style.on[i]}, {"params", paramsToJson(l.style.params[i])}};
        }
        o["style"] = st;
    }
    return o;
}

Layer layerFromJson(const QJsonObject &o, const QHash<QString, QByteArray> &blobs)
{
    auto image = [&](const QString &key, QImage::Format fmt) {
        QImage img;
        img.loadFromData(blobs.value(key), "png");
        return img.isNull() ? img : img.convertToFormat(fmt);
    };
    Layer l;
    l.id = o["id"].toString();
    if (l.id.isEmpty())
        l.id = newLayerId();
    l.name = o["name"].toString();
    l.type = layerTypeFromKey(o["type"].toString());
    l.visible = o["visible"].toBool(true);
    l.locked = o["locked"].toBool();
    l.lockAlpha = o["lockAlpha"].toBool();
    l.lockPosition = o["lockPosition"].toBool();
    l.opacity = o["opacity"].toDouble(1);
    l.fillOpacity = o["fillOpacity"].toDouble(1);
    l.blend = blendModeFromKey(o["blend"].toString());
    l.clipped = o["clipped"].toBool();
    l.tag = color(o["tag"]);
    if (o.contains("mask")) {
        l.mask = image(o["mask"].toString(), QImage::Format_Grayscale8);
        l.maskEnabled = o["maskEnabled"].toBool(true);
    }
    switch (l.type) {
    case LayerType::Pixel:
        if (o.contains("image"))
            l.image = image(o["image"].toString(), QImage::Format_ARGB32_Premultiplied);
        l.offset = QPoint(o["x"].toInt(), o["y"].toInt());
        break;
    case LayerType::Text: {
        const QJsonObject t = o["text"].toObject();
        TextData &d = l.text;
        d.text = t["text"].toString();
        d.family = t["family"].toString(d.family);
        d.size = t["size"].toDouble(d.size);
        d.bold = t["bold"].toBool();
        d.italic = t["italic"].toBool();
        d.underline = t["underline"].toBool();
        d.strikeout = t["strikeout"].toBool();
        d.allCaps = t["allCaps"].toBool();
        d.color = color(t["color"], Qt::black);
        d.align = t["align"].toInt();
        d.letterSpacing = t["letterSpacing"].toDouble();
        d.lineHeight = t["lineHeight"].toDouble(1.2);
        d.pos = QPointF(t["x"].toDouble(), t["y"].toDouble());
        d.boxWidth = t["boxWidth"].toDouble();
        d.rotation = t["rotation"].toDouble();
        d.antialias = t["antialias"].toBool(true);
        break;
    }
    case LayerType::Shape: {
        const QJsonObject s = o["shape"].toObject();
        ShapeData &d = l.shape;
        d.kind = ShapeKind(s["kind"].toInt());
        d.rect = QRectF(s["x"].toDouble(), s["y"].toDouble(), s["w"].toDouble(), s["h"].toDouble());
        d.radius = s["radius"].toDouble(d.radius);
        d.sides = s["sides"].toInt(d.sides);
        d.innerRatio = s["innerRatio"].toDouble(d.innerRatio);
        d.rotation = s["rotation"].toDouble();
        d.fill = s["fill"].toBool(true);
        d.fillColor = color(s["fillColor"], d.fillColor);
        d.stroke = s["stroke"].toBool();
        d.strokeColor = color(s["strokeColor"], d.strokeColor);
        d.strokeWidth = s["strokeWidth"].toDouble(d.strokeWidth);
        d.dash = s["dash"].toInt();
        break;
    }
    case LayerType::Fill: {
        const QJsonObject f = o["fill"].toObject();
        FillData &d = l.fill;
        d.kind = FillKind(f["kind"].toInt());
        d.color = color(f["color"], d.color);
        d.gradient.stops = stopsFromJson(f["stops"].toArray());
        d.gradient.kind = GradientKind(f["gradientKind"].toInt());
        d.gradient.reverse = f["reverse"].toBool();
        d.angle = f["angle"].toDouble(90);
        d.scale = f["scale"].toDouble(100);
        d.color2 = color(f["color2"], d.color2);
        d.patternSize = f["patternSize"].toInt(32);
        break;
    }
    case LayerType::Adjustment: {
        const QJsonObject a = o["adjustment"].toObject();
        l.adjustment.kind = a["kind"].toString();
        l.adjustment.params = a["params"].toObject().toVariantMap();
        break;
    }
    case LayerType::Group:
        for (const QJsonValue &c : o["children"].toArray())
            l.children << layerFromJson(c.toObject(), blobs);
        l.expanded = o["expanded"].toBool(true);
        break;
    }
    const QJsonObject st = o["style"].toObject();
    for (int i = 0; i < int(Effect::Count); ++i) {
        const QJsonObject e = st[effectKey(Effect(i))].toObject();
        if (e.isEmpty())
            continue;
        l.style.on[i] = e["on"].toBool();
        l.style.params[i] = e["params"].toObject().toVariantMap();
    }
    return l;
}

QString ffmpegConvert(const QString &input, const QString &output, const QStringList &extra)
{
    const QString exe = ffmpeg::ffmpegPath();
    if (exe.isEmpty())
        return tr("FFmpeg est introuvable : il est nécessaire pour ce format.");
    QProcess p;
    QStringList args{"-hide_banner", "-loglevel", "error", "-y", "-i", input};
    args << extra << output;
    p.start(exe, args);
    if (!p.waitForFinished(60000) || p.exitCode() != 0)
        return tr("La conversion FFmpeg a échoué : %1").arg(QString::fromUtf8(p.readAllStandardError()).trimmed());
    return {};
}

} // namespace

QString projectExtension()
{
    return QStringLiteral("mtphoto");
}

QByteArray serialize(const Document &doc)
{
    Blobs blobs;
    QJsonArray layers;
    for (const Layer &l : doc.layers)
        layers.append(layerToJson(l, blobs));
    QJsonObject root{{"app", "Multitonic"}, {"width", doc.size.width()}, {"height", doc.size.height()},
                     {"dpi", doc.dpi}, {"active", doc.activeId}, {"layers", layers}};
    if (doc.hasSelection())
        root["selection"] = blobs.add("selection", doc.selection);
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_0);
    s << kMagic << kVersion << qCompress(QJsonDocument(root).toJson(QJsonDocument::Compact));
    s << quint32(blobs.list.size());
    for (const auto &b : blobs.list)
        s << b.first << b.second;
    return out;
}

bool deserialize(const QByteArray &data, Document &doc, QString *error)
{
    QDataStream s(data);
    s.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0, version = 0;
    QByteArray json;
    s >> magic >> version;
    if (magic != kMagic || version > kVersion) {
        if (error)
            *error = tr("Ce fichier n'est pas un projet Multitonic Photo valide.");
        return false;
    }
    s >> json;
    quint32 count = 0;
    s >> count;
    QHash<QString, QByteArray> blobs;
    for (quint32 i = 0; i < count && s.status() == QDataStream::Ok; ++i) {
        QString key;
        QByteArray bytes;
        s >> key >> bytes;
        blobs.insert(key, bytes);
    }
    const QJsonObject root = QJsonDocument::fromJson(qUncompress(json)).object();
    if (s.status() != QDataStream::Ok || root.isEmpty()) {
        if (error)
            *error = tr("Le projet est endommagé ou incomplet.");
        return false;
    }
    Document d;
    d.size = QSize(root["width"].toInt(), root["height"].toInt());
    if (d.size.isEmpty()) {
        if (error)
            *error = tr("Le projet est endommagé ou incomplet.");
        return false;
    }
    d.dpi = root["dpi"].toDouble(72);
    for (const QJsonValue &v : root["layers"].toArray())
        d.layers << layerFromJson(v.toObject(), blobs);
    d.activeId = root["active"].toString();
    if (!d.find(d.activeId) && !d.layers.isEmpty())
        d.activeId = d.layers.last().id;
    if (root.contains("selection")) {
        QImage sel;
        sel.loadFromData(blobs.value(root["selection"].toString()), "png");
        if (!sel.isNull())
            d.selection = sel.convertToFormat(QImage::Format_Grayscale8);
    }
    doc = d;
    return true;
}

bool saveProject(const Document &doc, const QString &path, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(serialize(doc));
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool loadProject(const QString &path, Document &doc, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return deserialize(f.readAll(), doc, error);
}

QImage readImage(const QString &path, QString *error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull()) {
        // Repli FFmpeg (WebP, AVIF, HEIC… selon la version installée).
        QTemporaryDir dir;
        const QString tmp = dir.filePath(QStringLiteral("image.png"));
        const QString err = ffmpegConvert(path, tmp, {"-frames:v", "1"});
        if (err.isEmpty())
            img.load(tmp);
        if (img.isNull()) {
            if (error)
                *error = reader.errorString().isEmpty() ? err : reader.errorString();
            return {};
        }
    }
    return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

bool writeImage(const QImage &source, const QString &path, const ExportOptions &opt, QString *error)
{
    QImage img = source;
    if (!qFuzzyCompare(opt.scale, 1.0) && opt.scale > 0)
        img = img.scaled(std::max(1, int(std::round(img.width() * opt.scale))), std::max(1, int(std::round(img.height() * opt.scale))),
                         Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QString fmt = opt.format.toLower();
    const bool opaque = fmt == "jpg" || fmt == "jpeg" || fmt == "bmp";
    if (opaque) {
        QImage flat(img.size(), QImage::Format_RGB32);
        flat.fill(opt.matte);
        QPainter p(&flat);
        p.drawImage(0, 0, img);
        p.end();
        img = flat;
    } else {
        img = img.convertToFormat(QImage::Format_ARGB32);
    }
    const QByteArray qtFmt = (fmt == "jpg" ? QByteArray("jpeg") : fmt.toLatin1());
    if (QImageWriter::supportedImageFormats().contains(qtFmt)) {
        QImageWriter w(path, qtFmt);
        if (fmt == "jpg" || fmt == "jpeg" || fmt == "webp")
            w.setQuality(fmt == "webp" && opt.lossless ? 100 : opt.quality);
        if (fmt == "jpg" || fmt == "jpeg")
            w.setOptimizedWrite(true);
        if (w.write(img))
            return true;
        if (fmt != "webp") {
            if (error)
                *error = w.errorString();
            return false;
        }
    }
    if (fmt == "webp") {
        QTemporaryDir dir;
        const QString tmp = dir.filePath(QStringLiteral("export.png"));
        img.save(tmp, "png");
        QStringList extra{"-c:v", "libwebp"};
        if (opt.lossless)
            extra << "-lossless" << "1";
        else
            extra << "-quality" << QString::number(opt.quality);
        const QString err = ffmpegConvert(tmp, path, extra);
        if (!err.isEmpty()) {
            if (error)
                *error = err;
            return false;
        }
        return true;
    }
    if (error)
        *error = tr("Format non pris en charge : %1").arg(fmt);
    return false;
}

QStringList imageSuffixes()
{
    return {"png", "jpg", "jpeg", "webp", "bmp", "gif", "tif", "tiff", "tga", "ico", "jfif", "avif", "heic"};
}

QStringList openFilters()
{
    QStringList pats;
    for (const QString &s : imageSuffixes())
        pats << "*." + s;
    return {tr("Images et projets (%1 *.%2)").arg(pats.join(' '), projectExtension()),
            tr("Projets Multitonic Photo (*.%1)").arg(projectExtension()), tr("Tous les fichiers (*)")};
}

bool isProjectFile(const QString &path)
{
    return QFileInfo(path).suffix().compare(projectExtension(), Qt::CaseInsensitive) == 0;
}

bool isImageFile(const QString &path)
{
    return imageSuffixes().contains(QFileInfo(path).suffix().toLower());
}

} // namespace mt::photo::io
