#pragma once

#include <QChar>
#include <QLocale>
#include <QString>
#include <QtMath>

namespace mt::fmt {

inline QString duration(double seconds)
{
    if (seconds <= 0)
        return QStringLiteral("--:--");
    const qint64 t = qRound64(seconds);
    const qint64 h = t / 3600, m = (t % 3600) / 60, s = t % 60;
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

inline QString size(qint64 bytes)
{
    if (bytes <= 0)
        return QStringLiteral("—");
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

inline QString bitrate(qint64 bitsPerSecond)
{
    if (bitsPerSecond <= 0)
        return QStringLiteral("—");
    if (bitsPerSecond >= 1000000)
        return QStringLiteral("%1 Mb/s").arg(QLocale().toString(bitsPerSecond / 1e6, 'f', 1));
    return QStringLiteral("%1 kb/s").arg(bitsPerSecond / 1000);
}

// 29.97 → "29.97", 25 → "25", 23.976… → "23.976"
inline QString rate(double fps)
{
    if (fps <= 0)
        return QStringLiteral("—");
    QString s = QString::number(fps, 'f', 3);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.')))
        s.chop(1);
    return s;
}

} // namespace mt::fmt
