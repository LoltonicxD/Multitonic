#include "tools/editor/RenderGraph.h"

#include "tools/editor/ColorLut.h"
#include "tools/editor/Effects.h"
#include "tools/editor/TextRenderer.h"
#include "tools/editor/ZoomMotion.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QObject>

#include <algorithm>
#include <cmath>

namespace mt::editor {

namespace {

const char *kAudioFormat = "aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo";

int even(double v)
{
    return std::max(2, int(std::lround(v / 2.0)) * 2);
}

} // namespace

// ---------------------------------------------------------------------------
// ExportSettings
// ---------------------------------------------------------------------------

int ExportSettings::crf() const
{
    const bool hevc = videoCodec == QLatin1String("libx265");
    switch (quality) {
    case Quality::Maximum: return hevc ? 18 : 16;
    case Quality::High: return hevc ? 22 : 19;
    case Quality::Balanced: return hevc ? 26 : 23;
    case Quality::Compact: return hevc ? 30 : 27;
    }
    return 20;
}

QStringList ExportSettings::encoderArguments() const
{
    QStringList a;
    const QString q = QString::number(crf());
    if (videoCodec == QLatin1String("libx265"))
        a << "-c:v" << "libx265" << "-preset" << "medium" << "-crf" << q << "-tag:v" << "hvc1";
    else if (videoCodec == QLatin1String("h264_nvenc"))
        a << "-c:v" << "h264_nvenc" << "-preset" << "p5" << "-rc" << "vbr" << "-cq" << q << "-b:v" << "0";
    else
        a << "-c:v" << "libx264" << "-preset" << "medium" << "-crf" << q;
    a << "-pix_fmt" << "yuv420p";
    a << "-c:a" << "aac" << "-b:a" << QStringLiteral("%1k").arg(audioBitrateKbps);
    if (container == QLatin1String("mp4") || container == QLatin1String("mov"))
        a << "-movflags" << "+faststart";
    return a;
}

namespace render {

QString number(double v)
{
    QString s = QString::number(v, 'f', 6);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.')))
        s.chop(1);
    return s.isEmpty() || s == QLatin1String("-0") ? QStringLiteral("0") : s;
}

QString geometryFilter(const VideoClip &clip, const QSize &frame)
{
    const int w = frame.width(), h = frame.height();
    QString f;
    if (clip.fit == FitMode::Fill)
        f = QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase:flags=bicubic,crop=%1:%2").arg(w).arg(h);
    else
        f = QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=bicubic,"
                           "pad=%1:%2:(ow-iw)/2:(oh-ih)/2:color=black")
                .arg(w)
                .arg(h);
    if (clip.zoom > 1.001)
        f += QStringLiteral(",scale=%1:%2:flags=bicubic,crop=%3:%4")
                 .arg(even(w * clip.zoom))
                 .arg(even(h * clip.zoom))
                 .arg(w)
                 .arg(h);
    return f + QStringLiteral(",setsar=1");
}

QString atempoChain(double speed)
{
    // atempo accepte 0.5 – 100 : on enchaîne les facteurs 0.5 pour descendre plus bas.
    QStringList parts;
    double s = std::clamp(speed, 0.01, 100.0);
    while (s < 0.5) {
        parts << QStringLiteral("atempo=0.5");
        s /= 0.5;
    }
    if (std::abs(s - 1) > 1e-6)
        parts << QStringLiteral("atempo=%1").arg(number(s));
    return parts.join(',');
}

RenderGraph build(const EditProject &project, const GraphOptions &opt)
{
    RenderGraph g;
    if (project.video.isEmpty()) {
        g.error = QObject::tr("La timeline est vide : ajoutez au moins un clip vidéo ou une image.");
        return g;
    }
    const double F = opt.fps > 0 ? opt.fps : project.fps;
    const QString fps = number(F);
    const QSize frame(even(opt.frame.width()), even(opt.frame.height()));
    QStringList chains;
    int inputCount = 0;
    auto addInput = [&](const QStringList &args) {
        g.inputs << args;
        return inputCount++;
    };
    QDir work(opt.workDir);
    if ((opt.color || opt.texts) && opt.video && (opt.workDir.isEmpty() || !work.exists())) {
        g.error = QObject::tr("Dossier de travail introuvable.");
        return g;
    }

    // ----- Clips de la piste principale -----
    QStringList vLabels, aLabels;
    for (int i = 0; i < project.video.size(); ++i) {
        const VideoClip &c = project.video.at(i);
        const double len = c.length();
        const bool image = c.kind == MediaKind::Image;
        const bool useAudio = !image && c.hasAudio && !c.muted && c.volume > 0.001;
        int idx = -1;
        if (opt.video || useAudio) {
            if (image)
                idx = addInput({"-loop", "1", "-framerate", fps, "-t", number(len), "-i", c.path});
            else
                idx = addInput({"-ss", number(c.in), "-t", number(c.out - c.in), "-i", c.path});
        }

        if (opt.video) {
            QString v = QStringLiteral("[%1:v]setpts=(PTS-STARTPTS)/%2,%3,fps=%4")
                            .arg(idx)
                            .arg(number(c.speed), geometryFilter(c, frame), fps);
            if (opt.color) {
                if (const auto lut = bakeGrade(c.color)) {
                    const QString name = QStringLiteral("color_%1.cube").arg(i);
                    if (!lut->save(work.filePath(name))) {
                        g.error = QObject::tr("Impossible d'écrire %1").arg(name);
                        return g;
                    }
                    v += QStringLiteral(",lut3d=file=%1:interp=tetrahedral").arg(name);
                }
            }
            if (const QString z = zoom::filter(c.zoomKeys, F); !z.isEmpty())
                v += ',' + z;
            if (!c.effects.isEmpty()) {
                effects::Context ctx;
                ctx.frame = frame;
                ctx.clipLength = len;
                ctx.fps = F;
                effects::appendFilters(v, chains, c.effects, ctx, QStringLiteral("fx%1_").arg(i));
            }
            v += QStringLiteral(",format=yuv420p,tpad=stop_mode=clone:stop_duration=2,trim=duration=%1,"
                                "setpts=PTS-STARTPTS[v%2]")
                     .arg(number(len))
                     .arg(i);
            chains << v;
            vLabels << QStringLiteral("[v%1]").arg(i);
        }

        QString a;
        if (useAudio) {
            a = QStringLiteral("[%1:a]asetpts=PTS-STARTPTS,aresample=48000,%2").arg(idx).arg(QLatin1String(kAudioFormat));
            if (const QString t = atempoChain(c.speed); !t.isEmpty())
                a += ',' + t;
            if (std::abs(c.volume - 1) > 1e-6)
                a += QStringLiteral(",volume=%1").arg(number(c.volume));
            a += QStringLiteral(",apad,atrim=duration=%1,asetpts=PTS-STARTPTS[a%2]").arg(number(len)).arg(i);
        } else {
            a = QStringLiteral("aevalsrc=0:c=stereo:s=48000:d=%1,%2[a%3]")
                    .arg(number(len))
                    .arg(QLatin1String(kAudioFormat))
                    .arg(i);
        }
        chains << a;
        aLabels << QStringLiteral("[a%1]").arg(i);
    }

    // ----- Assemblage : coupes franches et transitions -----
    QString vAcc = opt.video ? vLabels.first() : QString();
    QString aAcc = aLabels.first();
    double accDuration = project.video.first().length();
    for (int i = 1; i < project.video.size(); ++i) {
        const double d = project.transitionAfter(i - 1);
        const QString vOut = QStringLiteral("[vj%1]").arg(i), aOut = QStringLiteral("[aj%1]").arg(i);
        if (d > 0) {
            if (opt.video)
                chains << QStringLiteral("%1%2xfade=transition=%3:duration=%4:offset=%5%6")
                              .arg(vAcc, vLabels[i], project.video.at(i - 1).transition, number(d),
                                   number(accDuration - d), vOut);
            chains << QStringLiteral("%1%2acrossfade=d=%3%4").arg(aAcc, aLabels[i], number(d), aOut);
        } else {
            if (opt.video)
                chains << QStringLiteral("%1%2concat=n=2:v=1:a=0%3").arg(vAcc, vLabels[i], vOut);
            chains << QStringLiteral("%1%2concat=n=2:v=0:a=1%3").arg(aAcc, aLabels[i], aOut);
        }
        vAcc = vOut;
        aAcc = aOut;
        accDuration += project.video.at(i).length() - d;
    }
    g.duration = accDuration;

    // ----- Textes : images PNG superposées (entrée animée, partie fixe, sortie animée) -----
    if (opt.video && opt.texts) {
        int n = 0;
        for (const TextClip &t : project.texts) {
            if (t.text.trimmed().isEmpty() || t.start >= accDuration)
                continue;
            TextClip clip = t;
            const double end = std::min(t.end(), accDuration);
            const int total = std::max(1, int(std::lround((end - t.start) * F)));
            int animIn = 0, animOut = 0;
            const int animFrames = int(std::ceil(text::animationDuration(clip) * F));
            if (clip.loop != TextLoop::None) {
                animIn = total; // animation permanente : une image par trame
            } else {
                if (clip.animationIn != TextAnimation::None)
                    animIn = std::min(animFrames, total);
                // La sortie n'est jouée que si le texte n'est pas coupé par la fin de la vidéo.
                if (clip.animationOut != TextAnimation::None && t.end() <= accDuration + 1e-6)
                    animOut = std::min(animFrames, total - animIn);
            }
            const int still = total - animIn - animOut;
            const QString base = QStringLiteral("text_%1").arg(n);

            auto overlay = [&](int input, double at, const QString &tag) {
                const QString label = QStringLiteral("[t%1%2]").arg(n).arg(tag);
                const QString out = QStringLiteral("[vt%1%2]").arg(n).arg(tag);
                chains << QStringLiteral("[%1:v]format=rgba,setpts=PTS-STARTPTS+%2/TB%3").arg(input).arg(number(at), label);
                chains << QStringLiteral("%1%2overlay=eof_action=pass:format=auto%3").arg(vAcc, label, out);
                vAcc = out;
            };
            auto sequence = [&](const QString &tag, int first, int count) -> bool {
                for (int k = 0; k < count; ++k) {
                    const double local = (first + k) / F;
                    const QString file = work.filePath(QStringLiteral("%1_%2_%3.png").arg(base, tag).arg(k, 4, 10, QChar('0')));
                    if (!text::render(clip, frame, local).save(file, "PNG"))
                        return false;
                }
                const int input = addInput({"-framerate", fps, "-start_number", "0", "-i",
                                            work.filePath(QStringLiteral("%1_%2_%04d.png").arg(base, tag))});
                overlay(input, t.start + first / F, tag);
                return true;
            };
            bool ok = true;
            if (animIn > 0)
                ok &= sequence(QStringLiteral("in"), 0, animIn);
            if (ok && still > 0) {
                const QString file = work.filePath(base + QStringLiteral(".png"));
                ok &= text::render(clip, frame, clip.duration / 2).save(file, "PNG");
                // Image fixe : pendant l'animation, isAnimatedAt est faux au milieu du texte.
                const int input = addInput({"-loop", "1", "-framerate", fps, "-t", number(still / F), "-i", file});
                overlay(input, t.start + animIn / F, QStringLiteral("s"));
            }
            if (ok && animOut > 0)
                ok &= sequence(QStringLiteral("out"), total - animOut, animOut);
            if (!ok) {
                g.error = QObject::tr("Impossible d'écrire les images des textes.");
                return g;
            }
            ++n;
        }
    }

    // ----- Sous-titres : une seule entrée (liste « concat » d'images PNG minutées) -----
    if (opt.video && opt.texts && !project.subtitles.isEmpty()) {
        QString list = QStringLiteral("ffconcat version 1.0\n");
        int files = 0;
        QString lastFile;
        auto entry = [&](const QString &file, double seconds) {
            list += QStringLiteral("file '%1'\nduration %2\n").arg(file, number(seconds));
            lastFile = file;
        };
        const QString blank = QStringLiteral("subs_blank.png");
        QImage empty(frame, QImage::Format_ARGB32_Premultiplied);
        empty.fill(Qt::transparent);
        bool ok = empty.save(work.filePath(blank), "PNG");
        double cursor = 0;
        const double frameDur = 1 / F;
        for (int i = 0; ok && i < project.subtitles.size(); ++i) {
            const TextClip cue = project.styledSubtitle(i);
            if (cue.text.trimmed().isEmpty())
                continue;
            const double start = std::max(cue.start, cursor), end = std::min(cue.end(), accDuration);
            if (end - start < frameDur)
                continue;
            if (start - cursor >= 1e-4)
                entry(blank, start - cursor);
            const int total = std::max(1, int(std::lround((end - start) * F)));
            const int anim = cue.animationIn == TextAnimation::None
                                 ? 0
                                 : std::min(total - 1, int(std::ceil(text::animationDuration(cue) * F)));
            for (int k = 0; ok && k < anim; ++k) {
                const QString file = QStringLiteral("sub_%1_%2.png").arg(i).arg(k);
                ok &= text::render(cue, frame, k / F).save(work.filePath(file), "PNG");
                entry(file, frameDur);
                ++files;
            }
            const QString file = QStringLiteral("sub_%1.png").arg(i);
            ok &= text::render(cue, frame, cue.duration / 2).save(work.filePath(file), "PNG");
            entry(file, std::max(frameDur, end - start - anim * frameDur));
            ++files;
            cursor = end;
        }
        if (!ok) {
            g.error = QObject::tr("Impossible d'écrire les images des sous-titres.");
            return g;
        }
        if (files > 0) {
            entry(blank, std::max(frameDur, accDuration - cursor));
            // Le démultiplexeur « concat » ignore la durée de la dernière entrée : on la répète.
            list += QStringLiteral("file '%1'\n").arg(lastFile);
            QFile f(work.filePath(QStringLiteral("subtitles.ffconcat")));
            if (!f.open(QIODevice::WriteOnly) || f.write(list.toUtf8()) < 0) {
                g.error = QObject::tr("Impossible d'écrire la liste des sous-titres.");
                return g;
            }
            f.close();
            const int input = addInput({"-f", "concat", "-safe", "0", "-i", QStringLiteral("subtitles.ffconcat")});
            chains << QStringLiteral("[%1:v]fps=%2,format=rgba,setpts=PTS-STARTPTS[subs]").arg(input).arg(fps);
            chains << QStringLiteral("%1[subs]overlay=eof_action=pass:format=auto[vsubs]").arg(vAcc);
            vAcc = QStringLiteral("[vsubs]");
        }
    }

    // ----- Piste audio (musique, voix off) mixée avec le son des clips -----
    QStringList mix{aAcc};
    int m = 0;
    for (const AudioClip &a : project.audio) {
        if (a.start >= accDuration || a.volume <= 0.001)
            continue;
        const double len = std::min(a.length(), accDuration - a.start);
        if (len < 0.01)
            continue;
        const int idx = addInput({"-ss", number(a.in), "-t", number(len), "-i", a.path});
        QString chain = QStringLiteral("[%1:a]asetpts=PTS-STARTPTS,aresample=48000,%2").arg(idx).arg(QLatin1String(kAudioFormat));
        if (std::abs(a.volume - 1) > 1e-6)
            chain += QStringLiteral(",volume=%1").arg(number(a.volume));
        if (a.fadeIn > 0)
            chain += QStringLiteral(",afade=t=in:st=0:d=%1").arg(number(std::min(a.fadeIn, len)));
        // Le fondu de sortie suit la fin réelle du clip (s'il n'est pas coupé par la fin de la vidéo).
        if (a.fadeOut > 0 && a.length() <= len + 1e-6)
            chain += QStringLiteral(",afade=t=out:st=%1:d=%2").arg(number(std::max(0.0, len - a.fadeOut)), number(a.fadeOut));
        const qint64 delay = qRound64(a.start * 1000);
        if (delay > 0)
            chain += QStringLiteral(",adelay=%1|%1").arg(delay);
        chain += QStringLiteral("[m%1]").arg(m);
        chains << chain;
        mix << QStringLiteral("[m%1]").arg(m);
        ++m;
    }
    if (mix.size() > 1) {
        chains << QStringLiteral("%1amix=inputs=%2:duration=first:dropout_transition=0:normalize=0[amix]")
                      .arg(mix.join(QString()))
                      .arg(mix.size());
        aAcc = QStringLiteral("[amix]");
    }

    if (!opt.video && opt.audioStart > 0) {
        chains << QStringLiteral("%1atrim=start=%2,asetpts=PTS-STARTPTS[apre]").arg(aAcc, number(opt.audioStart));
        aAcc = QStringLiteral("[apre]");
        g.duration = std::max(0.0, accDuration - opt.audioStart);
    }

    g.filter = chains.join(';');
    g.videoLabel = vAcc;
    g.audioLabel = aAcc;
    return g;
}

QStringList exportArguments(const EditProject &project, const ExportSettings &settings, const QString &workDir,
                            const QString &output, double *duration, QString *error)
{
    GraphOptions opt;
    opt.frame = project.frameSize(settings.shortSide);
    opt.fps = settings.fps > 0 ? settings.fps : project.fps;
    opt.workDir = workDir;
    const RenderGraph g = build(project, opt);
    if (!g.isValid()) {
        if (error)
            *error = g.error;
        return {};
    }
    if (duration)
        *duration = g.duration;
    QStringList args{"-hide_banner", "-nostdin", "-y"};
    args << g.inputs;
    args << "-filter_complex" << g.filter << "-map" << g.videoLabel << "-map" << g.audioLabel;
    args << "-r" << number(opt.fps);
    args << settings.encoderArguments();
    args << "-t" << number(g.duration);
    args << output;
    return args;
}

QStringList audioPreviewArguments(const EditProject &project, double start, QString *error, double maxSeconds)
{
    GraphOptions opt;
    opt.video = false;
    opt.color = false;
    opt.texts = false;
    opt.audioStart = std::max(0.0, start);
    const RenderGraph g = build(project, opt);
    if (!g.isValid()) {
        if (error)
            *error = g.error;
        return {};
    }
    QStringList args{"-hide_banner", "-nostdin", "-loglevel", "error"};
    args << g.inputs;
    args << "-filter_complex" << g.filter << "-map" << g.audioLabel;
    if (maxSeconds > 0)
        args << "-t" << number(maxSeconds);
    args << "-f" << "s16le" << "-acodec" << "pcm_s16le" << "-ac" << "2" << "-ar" << QString::number(kAudioRate)
         << "pipe:1";
    return args;
}

QStringList speechAudioArguments(const EditProject &project, QString *error, double *duration)
{
    GraphOptions opt;
    opt.video = false;
    opt.color = false;
    opt.texts = false;
    const RenderGraph g = build(project, opt);
    if (!g.isValid()) {
        if (error)
            *error = g.error;
        return {};
    }
    if (duration)
        *duration = g.duration;
    QStringList args{"-hide_banner", "-nostdin", "-loglevel", "error"};
    args << g.inputs;
    args << "-filter_complex" << g.filter << "-map" << g.audioLabel;
    args << "-t" << number(g.duration);
    args << "-f" << "f32le" << "-acodec" << "pcm_f32le" << "-ac" << "1" << "-ar" << "16000" << "pipe:1";
    return args;
}

QStringList clipFrameArguments(const VideoClip &clip, const QSize &frame, double fps, double sourceTime,
                               bool singleFrame, double maxSeconds)
{
    QStringList a{"-hide_banner", "-nostdin", "-loglevel", "error"};
    const QString F = number(fps);
    if (clip.kind == MediaKind::Image) {
        a << "-loop" << "1" << "-framerate" << F;
        if (!singleFrame)
            a << "-readrate" << "1";
        a << "-i" << clip.path;
    } else {
        if (!singleFrame) {
            // Lecture au rythme réel (selon la vitesse du clip), avec un peu d'avance au départ.
            a << "-readrate" << number(std::max(0.25, clip.speed)) << "-readrate_initial_burst" << "1.5";
        }
        a << "-ss" << number(std::max(0.0, sourceTime)) << "-i" << clip.path;
    }
    a << "-an" << "-sn" << "-dn";
    a << "-vf"
      << QStringLiteral("setpts=(PTS-STARTPTS)/%1,%2,fps=%3")
             .arg(number(clip.speed), geometryFilter(clip, frame), F);
    if (singleFrame)
        a << "-frames:v" << "1";
    else if (maxSeconds > 0)
        a << "-t" << number(maxSeconds);
    a << "-f" << "rawvideo" << "-pix_fmt" << "rgba" << "pipe:1";
    return a;
}

} // namespace render

} // namespace mt::editor
