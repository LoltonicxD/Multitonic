#include "core/FFmpeg.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace mt::ffmpeg {

namespace {
const char *kSettingsKey = "ffmpeg/directory";

QString withExe(const QString &name)
{
#ifdef Q_OS_WIN
    return name + QStringLiteral(".exe");
#else
    return name;
#endif
}

QString existingIn(const QString &dir, const QString &name)
{
    if (dir.isEmpty())
        return {};
    for (const QString &sub : {QString(), QStringLiteral("bin"), QStringLiteral("ffmpeg"),
                               QStringLiteral("ffmpeg/bin")}) {
        const QFileInfo fi(QDir(dir).filePath(sub.isEmpty() ? withExe(name) : sub + '/' + withExe(name)));
        if (fi.isFile() && fi.isExecutable())
            return fi.absoluteFilePath();
    }
    return {};
}
} // namespace

QString customDirectory()
{
    return QSettings().value(kSettingsKey).toString();
}

void setCustomDirectory(const QString &dir)
{
    QSettings().setValue(kSettingsKey, dir);
}

QString executable(const QString &name)
{
    if (QString p = existingIn(customDirectory(), name); !p.isEmpty())
        return p;
    if (QString p = existingIn(QCoreApplication::applicationDirPath(), name); !p.isEmpty())
        return p;
    return QStandardPaths::findExecutable(name);
}

bool isAvailable()
{
    return !ffmpegPath().isEmpty() && !ffprobePath().isEmpty();
}

QStringList probeArguments(const QString &file)
{
    return {"-v", "error", "-print_format", "json", "-show_format", "-show_streams", file};
}

QStringList thumbnailArguments(const QString &input, const QString &output, double atSeconds)
{
    return {"-hide_banner", "-loglevel", "error", "-nostdin", "-y",
            "-ss", QString::number(qMax(0.0, atSeconds), 'f', 2),
            "-i", input,
            "-frames:v", "1",
            "-vf", "scale=480:-2:flags=bicubic",
            "-q:v", "3",
            output};
}

} // namespace mt::ffmpeg
