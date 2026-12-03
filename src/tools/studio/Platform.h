#pragma once

#include <QImage>
#include <QList>
#include <QMutex>
#include <QRect>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace mt::studio {

class AudioRing;

// Fonctions dépendantes du système : écrans, fenêtres, capture native (Windows).
namespace platform {

struct MonitorInfo
{
    QString name;
    QRect rect;        // pixels physiques, coordonnées du bureau
    int dxgiIndex = 0; // sortie DXGI (Desktop Duplication) correspondante
    bool primary = false;
};
QList<MonitorInfo> monitors();

struct WindowInfo
{
    quint64 handle = 0;
    QString title;
    QString exe;       // nom de l'exécutable (ex. « game.exe »)
    QString className;
    QSize size;
    // Identifiant stable enregistré dans les réglages : « exe|titre ».
    QString key() const { return exe + QLatin1Char('|') + title; }
};
// Fenêtres visibles et non minimisées (Windows uniquement ; vide ailleurs).
QList<WindowInfo> windows();
bool windowCaptureSupported();

// Capture d'une fenêtre par PrintWindow (rendu complet, fonctionne avec les applications
// accélérées de Windows 8.1+). Tourne dans son propre fil à la cadence demandée.
class WindowGrabber
{
public:
    using FrameCallback = std::function<void(const QImage &)>;
    using StatusCallback = std::function<void(const QString &)>;
    WindowGrabber() = default;
    ~WindowGrabber();
    void start(const QString &windowKey, double fps, bool cursor, bool clientOnly, FrameCallback onFrame,
               StatusCallback onStatus);
    void stop();

private:
    void run();
    std::thread m_thread;
    std::atomic<bool> m_running{false};
    QString m_key;
    double m_fps = 30;
    bool m_cursor = true;
    bool m_clientOnly = true;
    FrameCallback m_onFrame;
    StatusCallback m_onStatus;
};

// Capture du son d'une sortie (« Audio du bureau ») : WASAPI en mode loopback sous Windows.
struct AudioEndpoint
{
    QString id;
    QString name;
};
bool loopbackSupported();
QList<AudioEndpoint> loopbackEndpoints();

class LoopbackCapture
{
public:
    ~LoopbackCapture();
    // « deviceId » vide ou « default » = sortie par défaut. Les trames sont converties en
    // stéréo float à « sampleRate » et poussées dans « ring ».
    bool start(const QString &deviceId, int sampleRate, std::shared_ptr<AudioRing> ring, QString *error);
    void stop();

private:
    void run();
    std::thread m_thread;
    std::atomic<bool> m_running{false};
    QString m_device;
    int m_rate = 48000;
    std::shared_ptr<AudioRing> m_ring;
    QMutex m_errorMutex;
    QString m_error;
};

} // namespace platform
} // namespace mt::studio
