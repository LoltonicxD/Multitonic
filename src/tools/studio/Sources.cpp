#include "tools/studio/Sources.h"

#include "core/FFmpeg.h"
#include "core/MediaInfo.h"
#include "tools/studio/FFmpegReader.h"
#include "tools/studio/Platform.h"

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMovie>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QScreen>
#include <QTimer>

#ifdef MULTITONIC_HAS_AUDIO
#include <QAudioDevice>
#include <QAudioSource>
#include <QCamera>
#include <QCameraDevice>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QVideoFrame>
#include <QVideoSink>
#endif

#include <memory>

namespace mt::studio {

// ===========================================================================
// Arguments FFmpeg
// ===========================================================================
QSize fitCaptureSize(const QSize &native, const QSize &canvas, bool limit)
{
    QSize s = native;
    if (limit && canvas.isValid() && (s.width() > canvas.width() || s.height() > canvas.height()))
        s = native.scaled(canvas, Qt::KeepAspectRatio);
    return QSize(qMax(2, s.width() & ~1), qMax(2, s.height() & ~1));
}

QStringList screenCaptureArgs(const QString &method, int dxgiIndex, const QRect &rect, int fps, bool cursor,
                              const QSize &out)
{
    QStringList a{"-hide_banner", "-loglevel", "error", "-nostdin"};
    const QString scale = QStringLiteral("scale=%1:%2:flags=bicubic,format=bgra").arg(out.width()).arg(out.height());
    const QString f = QString::number(qBound(1, fps, 240));
    if (method == QLatin1String("dxgi")) {
        a << "-f" << "lavfi" << "-i"
          << QStringLiteral("ddagrab=output_idx=%1:framerate=%2:draw_mouse=%3").arg(dxgiIndex).arg(f).arg(cursor ? 1 : 0)
          << "-vf" << QStringLiteral("hwdownload,format=bgra,") + scale;
    } else if (method == QLatin1String("gdi")) {
        a << "-f" << "gdigrab" << "-framerate" << f << "-draw_mouse" << (cursor ? "1" : "0")
          << "-offset_x" << QString::number(rect.x()) << "-offset_y" << QString::number(rect.y())
          << "-video_size" << QStringLiteral("%1x%2").arg(rect.width()).arg(rect.height()) << "-i" << "desktop"
          << "-vf" << scale;
    } else if (method == QLatin1String("avfoundation")) {
        a << "-f" << "avfoundation" << "-capture_cursor" << (cursor ? "1" : "0") << "-framerate" << f << "-i"
          << QStringLiteral("Capture screen %1:none").arg(dxgiIndex) << "-vf" << scale;
    } else { // x11
        QString display = qEnvironmentVariable("DISPLAY");
        if (display.isEmpty())
            display = QStringLiteral(":0");
        a << "-f" << "x11grab" << "-framerate" << f << "-draw_mouse" << (cursor ? "1" : "0")
          << "-video_size" << QStringLiteral("%1x%2").arg(rect.width()).arg(rect.height()) << "-i"
          << QStringLiteral("%1+%2,%3").arg(display).arg(rect.x()).arg(rect.y()) << "-vf" << scale;
    }
    a << "-an" << "-f" << "rawvideo" << "-pix_fmt" << "bgra" << "pipe:1";
    return a;
}

QStringList mediaVideoArgs(const QString &input, bool loop, bool hwDecode, const QSize &out, bool realtime)
{
    QStringList a{"-hide_banner", "-loglevel", "error", "-nostdin"};
    if (hwDecode)
        a << "-hwaccel" << "auto";
    if (realtime)
        a << "-re";
    if (loop)
        a << "-stream_loop" << "-1";
    a << "-i" << input << "-an" << "-sn"
      << "-vf" << QStringLiteral("scale=%1:%2:flags=bicubic,format=bgra").arg(out.width()).arg(out.height())
      << "-f" << "rawvideo" << "-pix_fmt" << "bgra" << "pipe:1";
    return a;
}

QStringList mediaAudioArgs(const QString &input, bool loop, int sampleRate, bool realtime)
{
    QStringList a{"-hide_banner", "-loglevel", "error", "-nostdin"};
    if (realtime)
        a << "-re";
    if (loop)
        a << "-stream_loop" << "-1";
    a << "-i" << input << "-vn" << "-sn" << "-f" << "f32le" << "-ar" << QString::number(sampleRate) << "-ac" << "2"
      << "pipe:1";
    return a;
}

namespace {

QString ffmpegMissing()
{
    return QObject::tr("FFmpeg est introuvable (Paramètres de Multitonic ▸ FFmpeg).");
}

// ===========================================================================
// Couleur, image, texte, scène
// ===========================================================================
class ColorSource : public Source
{
public:
    using Source::Source;
    void start() override
    {
        const QSize canvas = canvasSize();
        const int w = qMax(1, m_settings.value("width", canvas.width()).toInt());
        const int h = qMax(1, m_settings.value("height", canvas.height()).toInt());
        QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(m_settings.value("color", QStringLiteral("#ff3a3f58")).toString()));
        publish(img);
    }
};

class ImageSource : public Source
{
public:
    using Source::Source;
    void start() override
    {
        const QString path = m_settings.value("file").toString();
        if (path.isEmpty()) {
            setStatus(tr("Choisissez une image."));
            return;
        }
        auto *movie = new QMovie(path, QByteArray(), this);
        if (movie->isValid() && movie->frameCount() > 1) {
            m_movie = movie;
            connect(movie, &QMovie::frameChanged, this, [this] {
                if (m_movie)
                    publish(m_movie->currentImage().convertToFormat(QImage::Format_ARGB32_Premultiplied));
            });
            movie->start();
            setStatus(QString());
            return;
        }
        delete movie;
        QImage img(path);
        if (img.isNull()) {
            setStatus(tr("Image illisible : %1").arg(QFileInfo(path).fileName()));
            return;
        }
        setStatus(QString());
        publish(img.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    }
    void stop() override
    {
        if (m_movie) {
            m_movie->stop();
            m_movie->deleteLater();
            m_movie = nullptr;
        }
    }

private:
    QPointer<QMovie> m_movie;
};

class TextSource : public Source
{
public:
    using Source::Source;
    void start() override
    {
        render();
        if (m_settings.value("fromFile", false).toBool()) {
            if (!m_timer) {
                m_timer = new QTimer(this);
                m_timer->setInterval(1000);
                connect(m_timer, &QTimer::timeout, this, [this] { render(); });
            }
            m_timer->start();
        }
    }
    void stop() override
    {
        if (m_timer)
            m_timer->stop();
    }

private:
    void render()
    {
        QVariantMap s = withDefaults(sourceProperties(QStringLiteral("text")), m_settings);
        if (s.value("fromFile").toBool()) {
            QFile f(s.value("file").toString());
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                s.insert("text", QString::fromUtf8(f.readAll()).trimmed());
                setStatus(QString());
            } else {
                setStatus(tr("Fichier texte illisible."));
            }
        }
        const QString key = QString::number(qHash(QVariant(s).toString())) + s.value("text").toString();
        if (key == m_lastKey && !frame().isNull())
            return;
        m_lastKey = key;
        publish(renderTextImage(s));
    }
    QTimer *m_timer = nullptr;
    QString m_lastKey;
};

class SceneSource : public Source
{
public:
    using Source::Source;
};

// ===========================================================================
// Média (fichier ou flux réseau)
// ===========================================================================
class MediaSource : public Source
{
public:
    MediaSource(const QString &id, const QString &type) : Source(id, type)
    {
        m_video = std::make_unique<CaptureProcess>(
            [this](const QImage &img) { publish(img); }, nullptr,
            [this](int code, const QString &err, qint64) {
                if (code != 0 && !err.isEmpty())
                    setStatus(err);
            });
        m_audioProc = std::make_unique<CaptureProcess>(
            nullptr, [this](const float *d, int n) { pushAudio(d, n); }, nullptr);
    }
    ~MediaSource() override { stop(); }

    void start() override
    {
        const QString input = inputPath();
        if (input.isEmpty()) {
            setStatus(tr("Choisissez un fichier ou une adresse de flux."));
            return;
        }
        const QString ffmpeg = ffmpeg::ffmpegPath(), ffprobe = ffmpeg::ffprobePath();
        if (ffmpeg.isEmpty() || ffprobe.isEmpty()) {
            setStatus(ffmpegMissing());
            return;
        }
        setStatus(tr("Analyse du média…"));
        auto *probe = new QProcess(this);
        m_probe = probe;
        connect(probe, &QProcess::finished, this, [this, probe, input, ffmpeg](int, QProcess::ExitStatus) {
            probe->deleteLater();
            if (m_probe != probe)
                return;
            const MediaInfo info = MediaInfo::fromProbeJson(probe->readAllStandardOutput());
            if (!info.valid || (!info.hasVideo && !info.hasAudio)) {
                setStatus(tr("Média illisible ou flux indisponible."));
                return;
            }
            setStatus(QString());
            const bool loop = m_settings.value("loop", true).toBool() && !isNetwork();
            const bool hw = m_settings.value("hwDecode", false).toBool();
            const bool restart = isNetwork() || loop;
            if (info.hasVideo) {
                const QSize out = fitCaptureSize(QSize(info.width, info.height), canvasSize(), true);
                m_video->start({ffmpeg, mediaVideoArgs(input, loop, hw, out), out, false, restart, 2000});
            }
            if (info.hasAudio && m_settings.value("audio", true).toBool())
                m_audioProc->start({ffmpeg, mediaAudioArgs(input, loop, mixerSampleRate()), QSize(), true, restart, 2000});
        });
        probe->start(ffprobe, ffmpeg::probeArguments(input));
    }
    void stop() override
    {
        if (m_probe) {
            m_probe->disconnect(this);
            m_probe->kill();
            m_probe->deleteLater();
            m_probe = nullptr;
        }
        m_video->stop();
        m_audioProc->stop();
        m_ring->clear();
    }

private:
    bool isNetwork() const { return !m_settings.value("local", true).toBool(); }
    QString inputPath() const
    {
        return isNetwork() ? m_settings.value("url").toString().trimmed() : m_settings.value("file").toString();
    }
    std::unique_ptr<CaptureProcess> m_video;
    std::unique_ptr<CaptureProcess> m_audioProc;
    QPointer<QProcess> m_probe;
};

// ===========================================================================
// Captures : écran, fenêtre, jeu
// ===========================================================================
class CaptureSource : public Source
{
public:
    CaptureSource(const QString &id, const QString &type) : Source(id, type)
    {
        m_proc = std::make_unique<CaptureProcess>(
            [this](const QImage &img) {
                publish(img);
                if (!m_gotFrame.exchange(true))
                    setStatus(QString());
            },
            nullptr,
            [this](int code, const QString &err, qint64 life) {
                // Desktop Duplication indisponible (pilote, autre carte, session distante) : repli sur GDI.
                if (m_method == QLatin1String("dxgi") && m_auto && (life < 5000 || !m_gotFrame)) {
                    QMetaObject::invokeMethod(this, [this] {
                        m_forceGdi = true;
                        reload();
                    }, Qt::QueuedConnection);
                    return;
                }
                if (code != 0)
                    setStatus(err.isEmpty() ? tr("La capture s'est arrêtée (code %1).").arg(code) : err);
            });
    }
    ~CaptureSource() override { stop(); }

    void start() override
    {
        m_gotFrame = false;
        const QVariantMap s = withDefaults(sourceProperties(m_type), m_settings);
        QString mode = m_type;
        if (m_type == QLatin1String("game"))
            mode = s.value("mode").toString() == QLatin1String("window") ? QStringLiteral("window")
                                                                         : QStringLiteral("display");
        const bool cursor = s.value("cursor").toBool();
        int fps = s.value("fps").toInt();
        if (fps <= 0)
            fps = 60;
        if (mode == QLatin1String("window"))
            startWindow(s, fps, cursor);
        else
            startDisplay(s, fps, cursor);
    }
    void stop() override
    {
        m_proc->stop();
        m_grabber.stop();
        if (m_qtTimer)
            m_qtTimer->stop();
    }

private:
    void startWindow(const QVariantMap &s, int fps, bool cursor)
    {
        if (!platform::windowCaptureSupported()) {
            setStatus(tr("La capture de fenêtre n'est disponible que sous Windows. Utilisez une capture d'écran."));
            return;
        }
        const QString key = s.value("window").toString();
        if (key.isEmpty()) {
            setStatus(tr("Choisissez une fenêtre."));
            return;
        }
        setStatus(tr("Recherche de la fenêtre…"));
        m_limit = s.value("limit", true).toBool();
        m_grabber.start(
            key, fps, cursor, s.value("clientOnly", true).toBool(),
            [this](const QImage &img) {
                const QSize out = fitCaptureSize(img.size(), canvasSize(), m_limit);
                publish(out == img.size() ? img : img.scaled(out, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            },
            [this](const QString &st) { setStatus(st); });
    }

    void startDisplay(const QVariantMap &s, int fps, bool cursor)
    {
        const QList<platform::MonitorInfo> mons = platform::monitors();
        if (mons.isEmpty()) {
            setStatus(tr("Aucun écran détecté."));
            return;
        }
        const int idx = qBound(0, s.value("monitor").toInt(), mons.size() - 1);
        const platform::MonitorInfo mon = mons.at(idx);
        QString method = s.value("method").toString();
        m_auto = method == QLatin1String("auto");
        if (m_auto) {
#if defined(Q_OS_WIN)
            method = (mon.dxgiIndex >= 0 && !m_forceGdi) ? QStringLiteral("dxgi") : QStringLiteral("gdi");
#elif defined(Q_OS_MACOS)
            method = QStringLiteral("avfoundation");
#else
            const bool x11 = !qEnvironmentVariableIsEmpty("DISPLAY")
                             && QGuiApplication::platformName() != QLatin1String("wayland");
            method = x11 ? QStringLiteral("x11") : QStringLiteral("qt");
#endif
        }
        m_method = method;
        const QSize out = fitCaptureSize(mon.rect.size(), canvasSize(), s.value("limit", true).toBool());
        if (method == QLatin1String("qt")) {
            startQtGrab(idx, fps, out);
            return;
        }
        const QString ffmpeg = ffmpeg::ffmpegPath();
        if (ffmpeg.isEmpty()) {
            setStatus(ffmpegMissing());
            return;
        }
        setStatus(tr("Démarrage de la capture…"));
        m_proc->start({ffmpeg, screenCaptureArgs(method, qMax(0, mon.dxgiIndex), mon.rect, fps, cursor, out), out,
                       false, true, 3000});
    }

    void startQtGrab(int screenIndex, int fps, const QSize &out)
    {
        if (!m_qtTimer) {
            m_qtTimer = new QTimer(this);
            m_qtTimer->setTimerType(Qt::PreciseTimer);
        }
        m_qtTimer->disconnect(this);
        connect(m_qtTimer, &QTimer::timeout, this, [this, screenIndex, out] {
            const QList<QScreen *> screens = QGuiApplication::screens();
            if (screens.isEmpty())
                return;
            QScreen *scr = screens.value(screenIndex, screens.first());
            const QImage img = scr->grabWindow(0).toImage();
            if (img.isNull())
                return;
            publish((img.size() == out ? img : img.scaled(out, Qt::IgnoreAspectRatio, Qt::SmoothTransformation))
                        .convertToFormat(QImage::Format_ARGB32_Premultiplied));
            setStatus(QString());
        });
        m_qtTimer->start(qMax(4, 1000 / qMax(1, fps)));
    }

    std::unique_ptr<CaptureProcess> m_proc;
    platform::WindowGrabber m_grabber;
    QTimer *m_qtTimer = nullptr;
    QString m_method;
    bool m_auto = false;
    bool m_forceGdi = false;
    bool m_limit = true;
    std::atomic<bool> m_gotFrame{false};
};

// ===========================================================================
// Caméra
// ===========================================================================
class CameraSource : public Source
{
public:
    CameraSource(const QString &id, const QString &type) : Source(id, type)
    {
        m_proc = std::make_unique<CaptureProcess>([this](const QImage &img) { publish(img); }, nullptr,
                                                  [this](int code, const QString &err, qint64) {
                                                      if (code != 0)
                                                          setStatus(err);
                                                  });
    }
    ~CameraSource() override { stop(); }

    void start() override
    {
#ifdef MULTITONIC_HAS_AUDIO
        const QString wanted = m_settings.value("device").toString();
        QCameraDevice device;
        for (const QCameraDevice &d : QMediaDevices::videoInputs())
            if (QString::fromUtf8(d.id()) == wanted || (wanted.isEmpty() && d.isDefault()))
                device = d;
        if (device.isNull() && wanted.isEmpty() && !QMediaDevices::videoInputs().isEmpty())
            device = QMediaDevices::videoInputs().first();
        if (device.isNull()) {
            setStatus(QMediaDevices::videoInputs().isEmpty() ? tr("Aucune caméra détectée.")
                                                             : tr("Caméra débranchée ou introuvable."));
            return;
        }
        m_camera = new QCamera(device, this);
        const QString fmt = m_settings.value("format").toString();
        for (const QCameraFormat &f : device.videoFormats()) {
            const QString key = QStringLiteral("%1x%2@%3").arg(f.resolution().width()).arg(f.resolution().height())
                                    .arg(qRound(f.maxFrameRate()));
            if (key == fmt) {
                m_camera->setCameraFormat(f);
                break;
            }
        }
        m_session = new QMediaCaptureSession(this);
        m_sink = new QVideoSink(this);
        m_session->setCamera(m_camera);
        m_session->setVideoSink(m_sink);
        connect(m_sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &f) {
            QImage img = f.toImage();
            if (!img.isNull()) {
                if (m_settings.value("mirror", false).toBool())
                    img = img.mirrored(true, false);
                publish(img.convertToFormat(QImage::Format_ARGB32_Premultiplied));
            }
        });
        connect(m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &msg) { setStatus(msg); });
        m_camera->start();
        setStatus(QString());
#else
        // Sans Qt Multimedia : capture via FFmpeg (dshow / v4l2) à partir du nom saisi.
        const QString name = m_settings.value("device").toString();
        const QString ffmpeg = ffmpeg::ffmpegPath();
        if (name.isEmpty() || ffmpeg.isEmpty()) {
            setStatus(name.isEmpty() ? tr("Saisissez le nom du périphérique.") : ffmpegMissing());
            return;
        }
        const QSize out(1280, 720);
        QStringList a{"-hide_banner", "-loglevel", "error", "-nostdin"};
#ifdef Q_OS_WIN
        a << "-f" << "dshow" << "-i" << QStringLiteral("video=%1").arg(name);
#else
        a << "-f" << "v4l2" << "-i" << name;
#endif
        a << "-vf" << QStringLiteral("scale=%1:%2,format=bgra").arg(out.width()).arg(out.height()) << "-f"
          << "rawvideo" << "-pix_fmt" << "bgra" << "pipe:1";
        m_proc->start({ffmpeg, a, out, false, true, 3000});
#endif
    }
    void stop() override
    {
#ifdef MULTITONIC_HAS_AUDIO
        if (m_camera) {
            m_camera->stop();
            delete m_session;
            delete m_sink;
            delete m_camera;
            m_session = nullptr;
            m_sink = nullptr;
            m_camera = nullptr;
        }
#endif
        m_proc->stop();
    }

private:
#ifdef MULTITONIC_HAS_AUDIO
    QCamera *m_camera = nullptr;
    QMediaCaptureSession *m_session = nullptr;
    QVideoSink *m_sink = nullptr;
#endif
    std::unique_ptr<CaptureProcess> m_proc;
};

// ===========================================================================
// Audio : entrée (micro) et sortie (son du bureau)
// ===========================================================================
class AudioCaptureSource : public Source
{
public:
    AudioCaptureSource(const QString &id, const QString &type) : Source(id, type) {}
    ~AudioCaptureSource() override { stop(); }

    void start() override
    {
        const QString dev = m_settings.value("device", QStringLiteral("default")).toString();
        if (dev == QLatin1String("disabled"))
            return;
        const bool output = m_type == QLatin1String("audio_out");
        if (output && platform::loopbackSupported()) {
            m_loopback = std::make_unique<platform::LoopbackCapture>();
            QString err;
            if (!m_loopback->start(dev, mixerSampleRate(), m_ring, &err))
                setStatus(err);
            else
                setStatus(QString());
            return;
        }
#ifdef MULTITONIC_HAS_AUDIO
        QAudioDevice device;
        if (output) {
            // PulseAudio / PipeWire : chaque sortie a une source « .monitor ».
            QByteArray outId = dev == QLatin1String("default") ? QMediaDevices::defaultAudioOutput().id() : dev.toUtf8();
            for (const QAudioDevice &d : QMediaDevices::audioInputs())
                if (d.id() == outId + ".monitor")
                    device = d;
            if (device.isNull()) {
                setStatus(tr("Capture du son de sortie indisponible sur ce système."));
                return;
            }
        } else if (dev == QLatin1String("default")) {
            device = QMediaDevices::defaultAudioInput();
        } else {
            for (const QAudioDevice &d : QMediaDevices::audioInputs())
                if (QString::fromUtf8(d.id()) == dev)
                    device = d;
        }
        if (device.isNull()) {
            setStatus(tr("Périphérique audio introuvable."));
            return;
        }
        QAudioFormat fmt;
        fmt.setSampleRate(mixerSampleRate());
        fmt.setChannelCount(2);
        fmt.setSampleFormat(QAudioFormat::Float);
        if (!device.isFormatSupported(fmt))
            fmt = device.preferredFormat();
        m_format = fmt;
        m_resampler.setRates(fmt.sampleRate(), mixerSampleRate());
        m_input = new QAudioSource(device, fmt, this);
        m_input->setBufferSize(fmt.bytesForDuration(100000));
        m_io = m_input->start();
        if (!m_io) {
            setStatus(tr("Impossible d'ouvrir « %1 ».").arg(device.description()));
            return;
        }
        connect(m_io, &QIODevice::readyRead, this, [this] {
            const QByteArray data = m_io->readAll();
            if (data.isEmpty())
                return;
            const std::vector<float> st = m_resampler.process(toStereoFloat(data.constData(), data.size(), m_format));
            if (!st.empty())
                pushAudio(st.data(), int(st.size() / 2));
        });
        setStatus(QString());
#else
        setStatus(tr("Capture audio indisponible : Multitonic a été compilé sans Qt Multimedia."));
#endif
    }
    void stop() override
    {
        if (m_loopback) {
            m_loopback->stop();
            m_loopback.reset();
        }
#ifdef MULTITONIC_HAS_AUDIO
        if (m_input) {
            m_input->stop();
            delete m_input;
            m_input = nullptr;
            m_io = nullptr;
        }
#endif
        m_ring->clear();
    }

private:
    std::unique_ptr<platform::LoopbackCapture> m_loopback;
#ifdef MULTITONIC_HAS_AUDIO
    QAudioSource *m_input = nullptr;
    QIODevice *m_io = nullptr;
    QAudioFormat m_format;
#endif
    LinearResampler m_resampler;
};

} // namespace

// ===========================================================================
// Fabrique et propriétés
// ===========================================================================
Source *createSourceImpl(const QString &type, const QString &id)
{
    if (type == QLatin1String("color"))
        return new ColorSource(id, type);
    if (type == QLatin1String("image"))
        return new ImageSource(id, type);
    if (type == QLatin1String("text"))
        return new TextSource(id, type);
    if (type == QLatin1String("scene"))
        return new SceneSource(id, type);
    if (type == QLatin1String("media"))
        return new MediaSource(id, type);
    if (type == QLatin1String("display") || type == QLatin1String("window") || type == QLatin1String("game"))
        return new CaptureSource(id, type);
    if (type == QLatin1String("camera"))
        return new CameraSource(id, type);
    if (type == QLatin1String("audio_in") || type == QLatin1String("audio_out"))
        return new AudioCaptureSource(id, type);
    return nullptr;
}

namespace {

QList<QPair<QString, QVariant>> monitorOptions()
{
    QList<QPair<QString, QVariant>> o;
    const QList<platform::MonitorInfo> mons = platform::monitors();
    for (int i = 0; i < mons.size(); ++i)
        o.append({mons.at(i).name, i});
    if (o.isEmpty())
        o.append({QObject::tr("Écran principal"), 0});
    return o;
}

QList<QPair<QString, QVariant>> windowOptions()
{
    QList<QPair<QString, QVariant>> o;
    for (const platform::WindowInfo &w : platform::windows())
        o.append({QStringLiteral("[%1] %2").arg(w.exe, w.title.left(80)), w.key()});
    return o;
}

QList<QPair<QString, QVariant>> fpsOptions()
{
    return {{QObject::tr("30 i/s"), 30}, {QObject::tr("60 i/s"), 60}, {QObject::tr("120 i/s"), 120},
            {QObject::tr("144 i/s"), 144}, {QObject::tr("24 i/s"), 24}, {QObject::tr("15 i/s (léger)"), 15}};
}

} // namespace

PropertyList sourceProperties(const QString &type, const SceneOptions &scenes)
{
    using P = Property;
    const QString images = QObject::tr("Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tga *.tif *.tiff)");
    if (type == QLatin1String("color"))
        return {P::color("color", QObject::tr("Couleur"), QColor(0x3a, 0x3f, 0x58)),
                P::integer("width", QObject::tr("Largeur"), Source::canvasSize().width(), 1, 16384, "px"),
                P::integer("height", QObject::tr("Hauteur"), Source::canvasSize().height(), 1, 16384, "px")};
    if (type == QLatin1String("image"))
        return {P::path("file", QObject::tr("Fichier image"), images),
                P::info(QObject::tr("Les GIF animés sont lus en boucle."))};
    if (type == QLatin1String("text"))
        return {P::boolean("fromFile", QObject::tr("Lire le texte depuis un fichier (mis à jour chaque seconde)"), false),
                P::multiline("text", QObject::tr("Texte"), QObject::tr("Nouveau texte")).when("fromFile", false),
                P::path("file", QObject::tr("Fichier texte"), QObject::tr("Texte (*.txt)")).when("fromFile", true),
                P::font("font", QObject::tr("Police"), QStringLiteral("Segoe UI")),
                P::integer("size", QObject::tr("Taille"), 72, 4, 1000, "px"),
                P::boolean("bold", QObject::tr("Gras"), true),
                P::boolean("italic", QObject::tr("Italique"), false),
                P::boolean("underline", QObject::tr("Souligné"), false),
                P::color("color", QObject::tr("Couleur"), Qt::white),
                P::slider("opacity", QObject::tr("Opacité"), 100, 0, 100, 1, "%"),
                P::list("align", QObject::tr("Alignement"),
                        {{QObject::tr("Gauche"), "left"}, {QObject::tr("Centre"), "center"}, {QObject::tr("Droite"), "right"}},
                        "left"),
                P::boolean("outline", QObject::tr("Contour"), false),
                P::integer("outlineSize", QObject::tr("Épaisseur du contour"), 4, 1, 40, "px").when("outline", true),
                P::color("outlineColor", QObject::tr("Couleur du contour"), Qt::black).when("outline", true),
                P::boolean("shadow", QObject::tr("Ombre portée"), false),
                P::color("shadowColor", QObject::tr("Couleur de l'ombre"), QColor(0, 0, 0, 180)).when("shadow", true),
                P::color("background", QObject::tr("Couleur de fond"), Qt::black),
                P::slider("bgOpacity", QObject::tr("Opacité du fond"), 0, 0, 100, 1, "%"),
                P::integer("padding", QObject::tr("Marge intérieure"), 16, 0, 400, "px"),
                P::boolean("wrap", QObject::tr("Retour à la ligne automatique"), false),
                P::integer("wrapWidth", QObject::tr("Largeur maximale"), 800, 16, 8000, "px").when("wrap", true)};
    if (type == QLatin1String("media"))
        return {P::boolean("local", QObject::tr("Fichier local"), true),
                P::path("file", QObject::tr("Fichier"),
                        QObject::tr("Médias (*.mp4 *.mkv *.mov *.avi *.webm *.flv *.ts *.m4v *.mp3 *.wav *.flac *.ogg "
                                    "*.m4a *.aac *.gif);;Tous les fichiers (*)"))
                    .when("local", true),
                P::text("url", QObject::tr("Adresse du flux"), QString())
                    .when("local", false)
                    .tip(QObject::tr("rtmp://, rtsp://, srt://, https://…/index.m3u8")),
                P::boolean("loop", QObject::tr("Lire en boucle"), true).when("local", true),
                P::boolean("audio", QObject::tr("Utiliser le son du média"), true),
                P::boolean("hwDecode", QObject::tr("Décodage matériel quand c'est possible"), false)};
    if (type == QLatin1String("display")) {
        QList<QPair<QString, QVariant>> methods{{QObject::tr("Automatique"), "auto"}};
#if defined(Q_OS_WIN)
        methods << QPair<QString, QVariant>{QObject::tr("DXGI Desktop Duplication (rapide)"), "dxgi"}
                << QPair<QString, QVariant>{QObject::tr("GDI (compatibilité)"), "gdi"};
#elif defined(Q_OS_MACOS)
        methods << QPair<QString, QVariant>{QStringLiteral("AVFoundation"), "avfoundation"};
#else
        methods << QPair<QString, QVariant>{QStringLiteral("X11 (x11grab)"), "x11"};
#endif
        methods << QPair<QString, QVariant>{QObject::tr("Qt (lent, universel)"), "qt"};
        return {P::list("monitor", QObject::tr("Écran"), monitorOptions(), 0),
                P::list("method", QObject::tr("Méthode de capture"), methods, "auto"),
                P::list("fps", QObject::tr("Cadence de capture"), fpsOptions(), 60),
                P::boolean("cursor", QObject::tr("Capturer le curseur"), true),
                P::boolean("limit", QObject::tr("Limiter à la taille du canevas (économise le processeur)"), true)};
    }
    if (type == QLatin1String("window")) {
        if (!platform::windowCaptureSupported())
            return {P::info(QObject::tr("La capture de fenêtre n'est disponible que sous Windows. Utilisez une "
                                        "capture d'écran ou une capture de jeu en plein écran."))};
        P win = P::list("window", QObject::tr("Fenêtre"), windowOptions(), QString());
        return {win,
                P::list("fps", QObject::tr("Cadence de capture"), fpsOptions(), 30),
                P::boolean("cursor", QObject::tr("Capturer le curseur"), true),
                P::boolean("clientOnly", QObject::tr("Zone cliente uniquement (sans barre de titre)"), true),
                P::boolean("limit", QObject::tr("Limiter à la taille du canevas"), true),
                P::info(QObject::tr("Capture par PrintWindow : fonctionne même si la fenêtre est recouverte. "
                                    "Si l'image reste noire (certains jeux DirectX), utilisez la capture de jeu "
                                    "en plein écran."))};
    }
    if (type == QLatin1String("game")) {
        PropertyList l{P::list("mode", QObject::tr("Mode"),
                               {{QObject::tr("Capturer un jeu en plein écran"), "fullscreen"},
                                {QObject::tr("Capturer une fenêtre de jeu"), "window"}},
                               "fullscreen"),
                       P::list("monitor", QObject::tr("Écran du jeu"), monitorOptions(), 0).when("mode", "fullscreen")};
        if (platform::windowCaptureSupported())
            l << P::list("window", QObject::tr("Fenêtre du jeu"), windowOptions(), QString()).when("mode", "window");
        l << P::list("fps", QObject::tr("Cadence de capture"), fpsOptions(), 60)
          << P::boolean("cursor", QObject::tr("Capturer le curseur"), false)
          << P::boolean("limit", QObject::tr("Limiter à la taille du canevas"), true)
          << P::info(QObject::tr("Plein écran : Desktop Duplication (DXGI), compatible avec les jeux DirectX, "
                                 "Vulkan et OpenGL en plein écran sans bordure ou exclusif, sans injection dans le "
                                 "jeu (aucun risque avec les anti-triche)."));
        l.last().when("mode", "fullscreen");
        return l;
    }
    if (type == QLatin1String("camera")) {
#ifdef MULTITONIC_HAS_AUDIO
        QList<QPair<QString, QVariant>> devices;
        QList<QPair<QString, QVariant>> formats{{QObject::tr("Par défaut du périphérique"), QString()}};
        for (const QCameraDevice &d : QMediaDevices::videoInputs()) {
            devices.append({d.description(), QString::fromUtf8(d.id())});
            for (const QCameraFormat &f : d.videoFormats()) {
                const QString key = QStringLiteral("%1x%2@%3").arg(f.resolution().width()).arg(f.resolution().height())
                                        .arg(qRound(f.maxFrameRate()));
                bool seen = false;
                for (const auto &o : formats)
                    seen |= o.second.toString() == key;
                if (!seen)
                    formats.append({QStringLiteral("%1 × %2 à %3 i/s").arg(f.resolution().width())
                                        .arg(f.resolution().height()).arg(qRound(f.maxFrameRate())), key});
            }
        }
        if (devices.isEmpty())
            return {P::info(QObject::tr("Aucune caméra détectée. Branchez-la puis rouvrez cette fenêtre."))};
        return {P::list("device", QObject::tr("Périphérique"), devices, devices.first().second),
                P::list("format", QObject::tr("Résolution et cadence"), formats, QString()),
                P::boolean("mirror", QObject::tr("Effet miroir"), false)};
#else
        return {P::text("device", QObject::tr("Nom du périphérique (DirectShow / v4l2)"), QString())};
#endif
    }
    if (type == QLatin1String("audio_in") || type == QLatin1String("audio_out")) {
        QList<QPair<QString, QVariant>> devices{{QObject::tr("Par défaut"), "default"}};
        if (type == QLatin1String("audio_out") && platform::loopbackSupported()) {
            for (const platform::AudioEndpoint &e : platform::loopbackEndpoints())
                devices.append({e.name, e.id});
        } else {
#ifdef MULTITONIC_HAS_AUDIO
            const auto list = type == QLatin1String("audio_in") ? QMediaDevices::audioInputs()
                                                                 : QMediaDevices::audioOutputs();
            for (const QAudioDevice &d : list)
                if (type == QLatin1String("audio_out") || !d.id().endsWith(".monitor"))
                    devices.append({d.description(), QString::fromUtf8(d.id())});
#endif
        }
        return {P::list("device", QObject::tr("Périphérique"), devices, "default")};
    }
    if (type == QLatin1String("scene"))
        return {P::list("scene", QObject::tr("Scène"), scenes, scenes.isEmpty() ? QVariant() : scenes.first().second)};
    return {};
}

} // namespace mt::studio
