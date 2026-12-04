#include "tools/removebg/OnnxRuntime.h"

#include "core/Download.h"
#include "core/Zip.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QMutex>
#include <QProcessEnvironment>
#include <QSysInfo>

#include <onnxruntime_c_api.h>

namespace mt::onnx {

namespace {

constexpr const char *kVersion = "1.20.1";

struct Runtime
{
    QLibrary library;
    const OrtApi *api = nullptr;
    OrtEnv *env = nullptr;
    QString path;
    QString version;
    QString error;
    bool tried = false;
};

Runtime &runtime()
{
    static Runtime r;
    return r;
}

QMutex &runtimeMutex()
{
    static QMutex m;
    return m;
}

QString statusMessage(const OrtApi *api, OrtStatus *status)
{
    if (!status)
        return {};
    const QString msg = QString::fromUtf8(api->GetErrorMessage(status));
    api->ReleaseStatus(status);
    return msg;
}

QString runtimeId()
{
    const QString arch = QSysInfo::currentCpuArchitecture();
    const bool arm = arch.startsWith(QLatin1String("arm64"));
#if defined(Q_OS_WIN)
    return arm ? QStringLiteral("win-arm64") : QStringLiteral("win-x64");
#elif defined(Q_OS_MACOS)
    return arm ? QStringLiteral("osx-arm64") : QStringLiteral("osx-x64");
#else
    return arm ? QStringLiteral("linux-arm64") : QStringLiteral("linux-x64");
#endif
}

} // namespace

QString libraryName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("onnxruntime.dll");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("libonnxruntime.dylib");
#else
    return QStringLiteral("libonnxruntime.so");
#endif
}

QString installDirectory()
{
    return QDir(toolsDirectory()).filePath(QStringLiteral("onnxruntime"));
}

QStringList candidatePaths()
{
    QStringList paths;
    const QString env = QProcessEnvironment::systemEnvironment().value(QStringLiteral("MULTITONIC_ONNXRUNTIME"));
    if (!env.isEmpty())
        paths << env;
    const QDir app(QCoreApplication::applicationDirPath());
    paths << app.filePath(libraryName());
#if !defined(Q_OS_WIN)
    paths << app.filePath(QStringLiteral("../lib/") + libraryName());
    for (const QString &v : {QStringLiteral(".1"), QStringLiteral(".") + QLatin1String(kVersion)})
        paths << app.filePath(libraryName() + v);
#endif
    paths << QDir(installDirectory()).filePath(libraryName());
    return paths;
}

QUrl packageUrl()
{
    return QUrl(QStringLiteral("https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/%1/"
                               "microsoft.ml.onnxruntime.%1.nupkg").arg(QLatin1String(kVersion)));
}

QString packageEntry()
{
    return QStringLiteral("runtimes/%1/native/%2").arg(runtimeId(), libraryName());
}

bool installFromPackage(const QString &packagePath, QString *error)
{
    zip::Reader reader;
    if (!reader.open(packagePath)) {
        if (error)
            *error = QObject::tr("Paquet ONNX Runtime illisible.");
        return false;
    }
    const QString entry = packageEntry();
    const QByteArray lib = reader.read(entry);
    if (lib.size() < 1024 * 1024) {
        if (error)
            *error = QObject::tr("Ce système (%1) n'est pas pris en charge par ONNX Runtime.").arg(runtimeId());
        return false;
    }
    QDir().mkpath(installDirectory());
    const QString target = QDir(installDirectory()).filePath(libraryName());
    QFile out(target + QStringLiteral(".new"));
    if (!out.open(QIODevice::WriteOnly) || out.write(lib) != lib.size()) {
        if (error)
            *error = QObject::tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(target));
        return false;
    }
    out.close();
    QFile::remove(target);
    if (!QFile::rename(out.fileName(), target)) {
        if (error)
            *error = QObject::tr("Impossible d'écrire %1").arg(QDir::toNativeSeparators(target));
        return false;
    }
    // Bibliothèque annexe (fournisseurs d'exécution), utile sous Windows.
    const QString sharedName = libraryName().replace(QLatin1String("onnxruntime"),
                                                     QLatin1String("onnxruntime_providers_shared"));
    const QByteArray shared = reader.read(QStringLiteral("runtimes/%1/native/%2").arg(runtimeId(), sharedName));
    if (!shared.isEmpty()) {
        QFile s(QDir(installDirectory()).filePath(sharedName));
        if (s.open(QIODevice::WriteOnly))
            s.write(shared);
    }
    QFile::remove(packagePath);
    return true;
}

bool isAvailable()
{
    if (runtime().api)
        return true;
    for (const QString &p : candidatePaths())
        if (QFileInfo(p).isFile())
            return true;
#if defined(Q_OS_LINUX)
    for (const char *dir : {"/usr/lib", "/usr/local/lib", "/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu"})
        if (QFileInfo::exists(QDir(QString::fromLatin1(dir)).filePath(QStringLiteral("libonnxruntime.so.1"))))
            return true;
#endif
    return false;
}

bool load(QString *error)
{
    QMutexLocker lock(&runtimeMutex());
    Runtime &r = runtime();
    if (r.api)
        return true;
    QStringList tries;
    for (const QString &p : candidatePaths())
        if (QFileInfo(p).isFile())
            tries << QFileInfo(p).absoluteFilePath();
#if !defined(Q_OS_WIN)
    // Bibliothèque du système (paquet de la distribution).
    tries << QStringLiteral("onnxruntime");
#endif
    QString lastError = QObject::tr("ONNX Runtime est introuvable.");
    for (const QString &path : tries) {
        r.library.unload();
        r.library.setFileName(path);
        if (path == QLatin1String("onnxruntime"))
            r.library.setFileNameAndVersion(path, 1);
        if (!r.library.load()) {
            lastError = r.library.errorString();
            continue;
        }
        using GetApiBase = const OrtApiBase *(ORT_API_CALL *)();
        auto getBase = reinterpret_cast<GetApiBase>(r.library.resolve("OrtGetApiBase"));
        const OrtApiBase *base = getBase ? getBase() : nullptr;
        if (!base) {
            lastError = QObject::tr("%1 n'est pas une bibliothèque ONNX Runtime.").arg(path);
            continue;
        }
        // On demande la version de l'en-tête, puis des versions plus anciennes (la table
        // de fonctions ne fait que s'allonger d'une version à l'autre).
        const OrtApi *api = nullptr;
        for (int v = ORT_API_VERSION; v >= 11 && !api; --v)
            api = base->GetApi(uint32_t(v));
        if (!api) {
            lastError = QObject::tr("Version d'ONNX Runtime trop ancienne (%1).")
                            .arg(QString::fromLatin1(base->GetVersionString()));
            continue;
        }
        OrtEnv *env = nullptr;
        const QString msg = statusMessage(api, api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "multitonic", &env));
        if (!env) {
            lastError = msg;
            continue;
        }
        r.api = api;
        r.env = env;
        r.path = r.library.fileName();
        r.version = QString::fromLatin1(base->GetVersionString());
        return true;
    }
    r.error = lastError;
    if (error)
        *error = lastError;
    return false;
}

QString loadedPath()
{
    return runtime().path;
}

QString version()
{
    return runtime().version;
}

// ---------------------------------------------------------------------------
// Session
// ---------------------------------------------------------------------------

struct Session::Impl
{
    const OrtApi *api = nullptr;
    OrtSession *session = nullptr;
    OrtMemoryInfo *memory = nullptr;
    QByteArray inputName;
    QByteArray outputName;

    ~Impl()
    {
        if (!api)
            return;
        if (session)
            api->ReleaseSession(session);
        if (memory)
            api->ReleaseMemoryInfo(memory);
    }
};

Session::Session() = default;
Session::~Session() = default;

bool Session::isOpen() const
{
    return d && d->session;
}

bool Session::open(const QString &modelPath, int threads, QString *error)
{
    d.reset();
    m_inputShape.clear();
    if (!load(error))
        return false;
    const OrtApi *api = runtime().api;
    auto impl = std::make_unique<Impl>();
    impl->api = api;

    OrtSessionOptions *options = nullptr;
    QString msg = statusMessage(api, api->CreateSessionOptions(&options));
    if (!options) {
        if (error)
            *error = msg;
        return false;
    }
    if (threads > 0)
        api->ReleaseStatus(api->SetIntraOpNumThreads(options, threads));
    api->ReleaseStatus(api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL));
#ifdef _WIN32
    const std::wstring path = QDir::toNativeSeparators(modelPath).toStdWString();
    msg = statusMessage(api, api->CreateSession(runtime().env, path.c_str(), options, &impl->session));
#else
    const QByteArray path = QFile::encodeName(modelPath);
    msg = statusMessage(api, api->CreateSession(runtime().env, path.constData(), options, &impl->session));
#endif
    api->ReleaseSessionOptions(options);
    if (!impl->session) {
        if (error)
            *error = QObject::tr("Modèle illisible : %1").arg(msg);
        return false;
    }

    OrtAllocator *allocator = nullptr;
    api->ReleaseStatus(api->GetAllocatorWithDefaultOptions(&allocator));
    char *name = nullptr;
    if (!api->SessionGetInputName(impl->session, 0, allocator, &name) && name) {
        impl->inputName = name;
        api->AllocatorFree(allocator, name);
    }
    name = nullptr;
    if (!api->SessionGetOutputName(impl->session, 0, allocator, &name) && name) {
        impl->outputName = name;
        api->AllocatorFree(allocator, name);
    }
    if (impl->inputName.isEmpty() || impl->outputName.isEmpty()) {
        if (error)
            *error = QObject::tr("Le modèle n'a pas l'entrée et la sortie attendues.");
        return false;
    }
    OrtTypeInfo *typeInfo = nullptr;
    if (!api->SessionGetInputTypeInfo(impl->session, 0, &typeInfo) && typeInfo) {
        const OrtTensorTypeAndShapeInfo *tensorInfo = nullptr;
        api->ReleaseStatus(api->CastTypeInfoToTensorInfo(typeInfo, &tensorInfo));
        size_t count = 0;
        if (tensorInfo && !api->GetDimensionsCount(tensorInfo, &count) && count > 0 && count < 8) {
            std::vector<int64_t> dims(count);
            api->ReleaseStatus(api->GetDimensions(tensorInfo, dims.data(), count));
            for (int64_t v : dims)
                m_inputShape << qint64(v);
        }
        api->ReleaseTypeInfo(typeInfo);
    }
    msg = statusMessage(api, api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &impl->memory));
    if (!impl->memory) {
        if (error)
            *error = msg;
        return false;
    }
    d = std::move(impl);
    m_path = modelPath;
    return true;
}

bool Session::run(const std::vector<float> &input, const QVector<qint64> &shape, std::vector<float> *output,
                  QVector<qint64> *outputShape, QString *error)
{
    if (!isOpen()) {
        if (error)
            *error = QObject::tr("Aucun modèle chargé.");
        return false;
    }
    const OrtApi *api = d->api;
    std::vector<int64_t> dims(shape.begin(), shape.end());
    OrtValue *in = nullptr;
    QString msg = statusMessage(api, api->CreateTensorWithDataAsOrtValue(
                                         d->memory, const_cast<float *>(input.data()), input.size() * sizeof(float),
                                         dims.data(), dims.size(), ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in));
    if (!in) {
        if (error)
            *error = msg;
        return false;
    }
    const char *inNames[] = {d->inputName.constData()};
    const char *outNames[] = {d->outputName.constData()};
    OrtValue *out = nullptr;
    msg = statusMessage(api, api->Run(d->session, nullptr, inNames, &in, 1, outNames, 1, &out));
    api->ReleaseValue(in);
    if (!out) {
        if (error)
            *error = QObject::tr("Échec de l'analyse : %1").arg(msg);
        return false;
    }
    OrtTensorTypeAndShapeInfo *info = nullptr;
    api->ReleaseStatus(api->GetTensorTypeAndShape(out, &info));
    size_t count = 0, elements = 0;
    std::vector<int64_t> outDims;
    if (info) {
        api->ReleaseStatus(api->GetDimensionsCount(info, &count));
        outDims.resize(count);
        api->ReleaseStatus(api->GetDimensions(info, outDims.data(), count));
        api->ReleaseStatus(api->GetTensorShapeElementCount(info, &elements));
        api->ReleaseTensorTypeAndShapeInfo(info);
    }
    float *data = nullptr;
    api->ReleaseStatus(api->GetTensorMutableData(out, reinterpret_cast<void **>(&data)));
    if (!data || elements == 0) {
        api->ReleaseValue(out);
        if (error)
            *error = QObject::tr("Le modèle n'a rien renvoyé.");
        return false;
    }
    output->assign(data, data + elements);
    if (outputShape) {
        outputShape->clear();
        for (int64_t v : outDims)
            *outputShape << qint64(v);
    }
    api->ReleaseValue(out);
    return true;
}

} // namespace mt::onnx
