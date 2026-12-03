#include "tools/studio/Platform.h"

#include "tools/studio/AudioDsp.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>

#include <chrono>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <dxgi.h>
#include <initguid.h>
#include <mmdeviceapi.h>      // inclut propsys.h (DEFINE_PROPERTYKEY) : doit précéder les clés ci-dessous
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmreg.h>
#endif

namespace mt::studio::platform {

// ===========================================================================
// Écrans
// ===========================================================================
#ifdef Q_OS_WIN
namespace {

BOOL CALLBACK monitorProc(HMONITOR hmon, HDC, LPRECT, LPARAM data)
{
    auto *list = reinterpret_cast<QList<QPair<HMONITOR, MonitorInfo>> *>(data);
    MONITORINFOEXW mi;
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hmon, &mi))
        return TRUE;
    MonitorInfo info;
    info.rect = QRect(mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                      mi.rcMonitor.bottom - mi.rcMonitor.top);
    info.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    info.name = QString::fromWCharArray(mi.szDevice);
    info.dxgiIndex = -1;
    list->append({hmon, info});
    return TRUE;
}

} // namespace
#endif

QList<MonitorInfo> monitors()
{
    QList<MonitorInfo> out;
#ifdef Q_OS_WIN
    QList<QPair<HMONITOR, MonitorInfo>> list;
    EnumDisplayMonitors(nullptr, nullptr, monitorProc, reinterpret_cast<LPARAM>(&list));
    // Correspondance avec les sorties DXGI de la carte principale (utilisées par Desktop Duplication).
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)))) {
        IDXGIAdapter1 *adapter = nullptr;
        if (SUCCEEDED(factory->EnumAdapters1(0, &adapter))) {
            IDXGIOutput *output = nullptr;
            for (UINT i = 0; adapter->EnumOutputs(i, &output) != DXGI_ERROR_NOT_FOUND; ++i) {
                DXGI_OUTPUT_DESC desc;
                if (SUCCEEDED(output->GetDesc(&desc)))
                    for (auto &entry : list)
                        if (entry.first == desc.Monitor)
                            entry.second.dxgiIndex = int(i);
                output->Release();
            }
            adapter->Release();
        }
        factory->Release();
    }
    int n = 1;
    for (auto &entry : list) {
        MonitorInfo m = entry.second;
        m.name = QObject::tr("Écran %1 : %2×%3%4")
                     .arg(n++)
                     .arg(m.rect.width())
                     .arg(m.rect.height())
                     .arg(m.primary ? QObject::tr(" (principal)") : QString());
        out.append(m);
    }
#else
    int n = 1;
    for (QScreen *s : QGuiApplication::screens()) {
        MonitorInfo m;
        const qreal dpr = s->devicePixelRatio();
        const QRect g = s->geometry();
        m.rect = QRect(int(g.x() * dpr), int(g.y() * dpr), int(g.width() * dpr), int(g.height() * dpr));
        m.primary = s == QGuiApplication::primaryScreen();
        m.dxgiIndex = n - 1;
        m.name = QObject::tr("Écran %1 : %2×%3%4")
                     .arg(n++)
                     .arg(m.rect.width())
                     .arg(m.rect.height())
                     .arg(m.primary ? QObject::tr(" (principal)") : QString());
        out.append(m);
    }
#endif
    return out;
}

// ===========================================================================
// Fenêtres
// ===========================================================================
#ifdef Q_OS_WIN
namespace {

QString exeOf(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return QStringLiteral("<self>");
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc)
        return {};
    wchar_t buf[MAX_PATH];
    DWORD len = MAX_PATH;
    QString exe;
    if (QueryFullProcessImageNameW(proc, 0, buf, &len))
        exe = QFileInfo(QString::fromWCharArray(buf, int(len))).fileName();
    CloseHandle(proc);
    return exe;
}

BOOL CALLBACK windowProc(HWND hwnd, LPARAM data)
{
    auto *list = reinterpret_cast<QList<WindowInfo> *>(data);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
        return TRUE;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW)
        return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr)
        return TRUE;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return TRUE;
    wchar_t title[512];
    const int len = GetWindowTextW(hwnd, title, 512);
    if (len <= 0)
        return TRUE;
    WindowInfo w;
    w.handle = quint64(reinterpret_cast<quintptr>(hwnd));
    w.title = QString::fromWCharArray(title, len);
    w.exe = exeOf(hwnd);
    if (w.exe == QLatin1String("<self>"))
        return TRUE;
    wchar_t cls[256];
    const int clen = GetClassNameW(hwnd, cls, 256);
    w.className = QString::fromWCharArray(cls, qMax(0, clen));
    RECT rc;
    if (GetClientRect(hwnd, &rc))
        w.size = QSize(rc.right - rc.left, rc.bottom - rc.top);
    if (w.size.width() < 2 || w.size.height() < 2)
        return TRUE;
    list->append(w);
    return TRUE;
}

HWND findWindowByKey(const QString &key)
{
    const QString exe = key.section(QLatin1Char('|'), 0, 0);
    const QString title = key.section(QLatin1Char('|'), 1);
    const QList<WindowInfo> all = windows();
    for (const WindowInfo &w : all)
        if (w.exe == exe && w.title == title)
            return reinterpret_cast<HWND>(quintptr(w.handle));
    // Le titre change souvent (onglets, nom du niveau…) : on se rabat sur l'exécutable…
    if (!exe.isEmpty())
        for (const WindowInfo &w : all)
            if (w.exe == exe)
                return reinterpret_cast<HWND>(quintptr(w.handle));
    // …puis sur le titre seul.
    for (const WindowInfo &w : all)
        if (w.title == title)
            return reinterpret_cast<HWND>(quintptr(w.handle));
    return nullptr;
}

} // namespace
#endif

QList<WindowInfo> windows()
{
    QList<WindowInfo> list;
#ifdef Q_OS_WIN
    EnumWindows(windowProc, reinterpret_cast<LPARAM>(&list));
#endif
    return list;
}

bool windowCaptureSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

WindowGrabber::~WindowGrabber()
{
    stop();
}

void WindowGrabber::start(const QString &windowKey, double fps, bool cursor, bool clientOnly, FrameCallback onFrame,
                          StatusCallback onStatus)
{
    stop();
    m_key = windowKey;
    m_fps = qBound(1.0, fps, 240.0);
    m_cursor = cursor;
    m_clientOnly = clientOnly;
    m_onFrame = std::move(onFrame);
    m_onStatus = std::move(onStatus);
    m_running = true;
    m_thread = std::thread([this] { run(); });
}

void WindowGrabber::stop()
{
    m_running = false;
    if (m_thread.joinable())
        m_thread.join();
}

void WindowGrabber::run()
{
#ifdef Q_OS_WIN
    using clock = std::chrono::steady_clock;
    const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0 / m_fps));
    auto next = clock::now();
    HWND hwnd = nullptr;
    auto lastSearch = clock::now() - std::chrono::seconds(10);
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    void *bits = nullptr;
    QSize bmpSize;
    QString lastStatus;
    auto status = [&](const QString &s) {
        if (s != lastStatus && m_onStatus)
            m_onStatus(s);
        lastStatus = s;
    };

    while (m_running) {
        next += period;
        const auto now = clock::now();
        if (!hwnd || !IsWindow(hwnd)) {
            hwnd = nullptr;
            if (now - lastSearch > std::chrono::seconds(1)) {
                lastSearch = now;
                hwnd = findWindowByKey(m_key);
            }
            if (!hwnd) {
                status(QObject::tr("Fenêtre introuvable : elle sera capturée dès son ouverture."));
                std::this_thread::sleep_until(next);
                continue;
            }
        }
        if (IsIconic(hwnd)) {
            status(QObject::tr("La fenêtre est réduite."));
            std::this_thread::sleep_until(next);
            continue;
        }
        RECT rc;
        RECT wr;
        GetWindowRect(hwnd, &wr);
        if (m_clientOnly)
            GetClientRect(hwnd, &rc);
        else
            rc = {0, 0, wr.right - wr.left, wr.bottom - wr.top};
        const QSize size(rc.right - rc.left, rc.bottom - rc.top);
        if (size.width() < 2 || size.height() < 2) {
            std::this_thread::sleep_until(next);
            continue;
        }
        if (size != bmpSize) {
            if (bitmap) {
                SelectObject(memDC, oldBitmap);
                DeleteObject(bitmap);
            }
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = size.width();
            bmi.bmiHeader.biHeight = -size.height(); // de haut en bas
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            bitmap = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            oldBitmap = SelectObject(memDC, bitmap);
            bmpSize = size;
        }
        if (!bitmap || !bits) {
            std::this_thread::sleep_until(next);
            continue;
        }
        // PW_RENDERFULLCONTENT (2) : capture aussi les fenêtres composées par DirectComposition.
        UINT flags = 2;
        if (m_clientOnly)
            flags |= PW_CLIENTONLY;
        if (!PrintWindow(hwnd, memDC, flags)) {
            HDC wdc = m_clientOnly ? GetDC(hwnd) : GetWindowDC(hwnd);
            BitBlt(memDC, 0, 0, size.width(), size.height(), wdc, 0, 0, SRCCOPY);
            ReleaseDC(hwnd, wdc);
        }
        if (m_cursor) {
            CURSORINFO ci = {};
            ci.cbSize = sizeof(ci);
            if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)) {
                POINT p = ci.ptScreenPos;
                if (m_clientOnly) {
                    ScreenToClient(hwnd, &p);
                } else {
                    p.x -= wr.left;
                    p.y -= wr.top;
                }
                ICONINFO ii;
                if (GetIconInfo(ci.hCursor, &ii)) {
                    DrawIconEx(memDC, p.x - int(ii.xHotspot), p.y - int(ii.yHotspot), ci.hCursor, 0, 0, 0, nullptr,
                               DI_NORMAL);
                    if (ii.hbmMask)
                        DeleteObject(ii.hbmMask);
                    if (ii.hbmColor)
                        DeleteObject(ii.hbmColor);
                }
            }
        }
        GdiFlush();
        QImage img(size, QImage::Format_RGB32);
        const auto *src = static_cast<const quint32 *>(bits);
        for (int y = 0; y < size.height(); ++y) {
            auto *dst = reinterpret_cast<quint32 *>(img.scanLine(y));
            const quint32 *row = src + size_t(y) * size.width();
            for (int x = 0; x < size.width(); ++x)
                dst[x] = row[x] | 0xFF000000u;
        }
        status(QString());
        if (m_onFrame)
            m_onFrame(img);
        if (clock::now() > next + period * 4)
            next = clock::now(); // trop en retard : on ne cherche pas à rattraper
        std::this_thread::sleep_until(next);
    }
    if (bitmap) {
        SelectObject(memDC, oldBitmap);
        DeleteObject(bitmap);
    }
    DeleteDC(memDC);
    ReleaseDC(nullptr, screenDC);
#else
    if (m_onStatus)
        m_onStatus(QObject::tr("La capture de fenêtre n'est disponible que sous Windows."));
#endif
}

// ===========================================================================
// Son du bureau (WASAPI loopback)
// ===========================================================================
bool loopbackSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QList<AudioEndpoint> loopbackEndpoints()
{
    QList<AudioEndpoint> out;
#ifdef Q_OS_WIN
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void **>(&en)))) {
        IMMDeviceCollection *col = nullptr;
        if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col))) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                IMMDevice *dev = nullptr;
                if (FAILED(col->Item(i, &dev)))
                    continue;
                AudioEndpoint ep;
                LPWSTR id = nullptr;
                if (SUCCEEDED(dev->GetId(&id))) {
                    ep.id = QString::fromWCharArray(id);
                    CoTaskMemFree(id);
                }
                IPropertyStore *props = nullptr;
                if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props))) {
                    PROPVARIANT name;
                    PropVariantInit(&name);
                    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR)
                        ep.name = QString::fromWCharArray(name.pwszVal);
                    PropVariantClear(&name);
                    props->Release();
                }
                if (ep.name.isEmpty())
                    ep.name = ep.id;
                out.append(ep);
                dev->Release();
            }
            col->Release();
        }
        en->Release();
    }
    if (SUCCEEDED(init))
        CoUninitialize();
#endif
    return out;
}

LoopbackCapture::~LoopbackCapture()
{
    stop();
}

bool LoopbackCapture::start(const QString &deviceId, int sampleRate, std::shared_ptr<AudioRing> ring, QString *error)
{
    stop();
#ifdef Q_OS_WIN
    m_device = deviceId;
    m_rate = sampleRate;
    m_ring = std::move(ring);
    {
        QMutexLocker lock(&m_errorMutex);
        m_error.clear();
    }
    m_running = true;
    m_thread = std::thread([this] { run(); });
    return true;
#else
    Q_UNUSED(deviceId)
    Q_UNUSED(sampleRate)
    Q_UNUSED(ring)
    if (error)
        *error = QObject::tr("Capture du son du bureau indisponible sur ce système.");
    return false;
#endif
}

void LoopbackCapture::stop()
{
    m_running = false;
    if (m_thread.joinable())
        m_thread.join();
}

void LoopbackCapture::run()
{
#ifdef Q_OS_WIN
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = nullptr;
    IMMDevice *dev = nullptr;
    IAudioClient *client = nullptr;
    IAudioCaptureClient *capture = nullptr;
    WAVEFORMATEX *mix = nullptr;
    LinearResampler resampler;

    auto fail = [&](const QString &msg) {
        QMutexLocker lock(&m_errorMutex);
        m_error = msg;
    };

    // Boucle de reconnexion : le périphérique par défaut peut changer (casque branché…).
    while (m_running) {
        bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                             __uuidof(IMMDeviceEnumerator), reinterpret_cast<void **>(&en)));
        if (ok) {
            if (m_device.isEmpty() || m_device == QLatin1String("default"))
                ok = SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev));
            else
                ok = SUCCEEDED(en->GetDevice(reinterpret_cast<LPCWSTR>(m_device.utf16()), &dev));
        }
        if (ok)
            ok = SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(&client)));
        if (ok)
            ok = SUCCEEDED(client->GetMixFormat(&mix));
        if (ok)
            ok = SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, mix,
                                              nullptr));
        if (ok)
            ok = SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void **>(&capture)));
        if (ok)
            ok = SUCCEEDED(client->Start());

        if (ok) {
            fail(QString());
            bool isFloat = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
            if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
                const auto *ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mix);
                isFloat = IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
            }
            const int channels = qMax(1, int(mix->nChannels));
            const int bits = mix->wBitsPerSample;
            resampler.setRates(int(mix->nSamplesPerSec), m_rate);
            std::vector<float> stereo;
            while (m_running) {
                Sleep(5);
                UINT32 packet = 0;
                if (FAILED(capture->GetNextPacketSize(&packet)))
                    break; // périphérique perdu : on se reconnecte
                while (packet > 0 && m_running) {
                    BYTE *data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
                        break;
                    stereo.assign(size_t(frames) * 2, 0.f);
                    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data) {
                        for (UINT32 f = 0; f < frames; ++f) {
                            for (int ch = 0; ch < 2; ++ch) {
                                const int c = qMin(ch, channels - 1);
                                const BYTE *p = data + (size_t(f) * channels + c) * (bits / 8);
                                float v = 0;
                                if (isFloat && bits == 32)
                                    v = *reinterpret_cast<const float *>(p);
                                else if (bits == 16)
                                    v = *reinterpret_cast<const qint16 *>(p) / 32768.f;
                                else if (bits == 24)
                                    v = float((qint32(p[0] << 8 | p[1] << 16 | p[2] << 24) >> 8) / 8388608.0);
                                else if (bits == 32)
                                    v = float(*reinterpret_cast<const qint32 *>(p) / 2147483648.0);
                                stereo[size_t(f) * 2 + ch] = v;
                            }
                        }
                    }
                    capture->ReleaseBuffer(frames);
                    const std::vector<float> out = resampler.process(stereo);
                    if (m_ring && !out.empty())
                        m_ring->push(out.data(), int(out.size() / 2));
                    if (FAILED(capture->GetNextPacketSize(&packet)))
                        packet = 0;
                }
            }
            client->Stop();
        } else {
            fail(QObject::tr("Impossible d'ouvrir la sortie audio en mode loopback."));
        }

        if (capture) {
            capture->Release();
            capture = nullptr;
        }
        if (client) {
            client->Release();
            client = nullptr;
        }
        if (mix) {
            CoTaskMemFree(mix);
            mix = nullptr;
        }
        if (dev) {
            dev->Release();
            dev = nullptr;
        }
        if (en) {
            en->Release();
            en = nullptr;
        }
        for (int i = 0; i < 20 && m_running; ++i)
            Sleep(50); // nouvel essai dans 1 s
    }
    if (SUCCEEDED(init))
        CoUninitialize();
#endif
}

} // namespace mt::studio::platform
