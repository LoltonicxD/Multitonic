#include "core/Icons.h"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QSvgRenderer>

namespace mt::icons {

namespace {

QByteArray svgSource(const QString &path)
{
    static QHash<QString, QByteArray> cache;
    auto it = cache.find(path);
    if (it == cache.end()) {
        QFile f(path);
        it = cache.insert(path, f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray());
    }
    return it.value();
}

QPixmap render(const QByteArray &svg, int size)
{
    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    QPixmap pm(QSize(size, size) * dpr);
    pm.fill(Qt::transparent);
    QSvgRenderer renderer(svg);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter);
    painter.end();
    pm.setDevicePixelRatio(dpr);
    return pm;
}

} // namespace

QPixmap pixmap(const QString &name, const QColor &color, int size, bool filled)
{
    QByteArray svg = svgSource(QStringLiteral(":/icons/%1.svg").arg(name));
    svg.replace("currentColor", color.name().toUtf8());
    if (filled)
        svg.replace("fill=\"none\"", "fill=\"" + color.name().toUtf8() + "\"");
    return render(svg, size);
}

QIcon icon(const QString &name, const QColor &color, bool filled)
{
    QIcon ic;
    for (int s : {16, 20, 24, 32, 48})
        ic.addPixmap(pixmap(name, color, s, filled));
    return ic;
}

QIcon stateful(const QString &name, const QColor &off, const QColor &on)
{
    QIcon ic;
    for (int s : {16, 20, 24, 32}) {
        ic.addPixmap(pixmap(name, off, s), QIcon::Normal, QIcon::Off);
        ic.addPixmap(pixmap(name, on, s), QIcon::Normal, QIcon::On);
        ic.addPixmap(pixmap(name, on, s), QIcon::Active, QIcon::On);
        ic.addPixmap(pixmap(name, on.lighter(110), s), QIcon::Active, QIcon::Off);
    }
    return ic;
}

QPixmap logo(int size)
{
    return render(svgSource(QStringLiteral(":/logo/multitonic.svg")), size);
}

} // namespace mt::icons
