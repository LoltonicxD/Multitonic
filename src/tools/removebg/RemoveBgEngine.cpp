#include "tools/removebg/RemoveBgEngine.h"

#include "tools/removebg/OnnxRuntime.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QThread>

#include <algorithm>
#include <memory>

namespace mt::removebg {

namespace {

QMutex &sessionMutex()
{
    static QMutex m;
    return m;
}

std::unique_ptr<onnx::Session> &cachedSession()
{
    static std::unique_ptr<onnx::Session> s;
    return s;
}

} // namespace

Prediction predict(const QImage &image, const matting::Model &model, const QString &modelFile)
{
    Prediction p;
    if (image.isNull()) {
        p.error = QObject::tr("Image vide.");
        return p;
    }
    QElapsedTimer timer;
    timer.start();
    QMutexLocker lock(&sessionMutex());
    auto &session = cachedSession();
    if (!session || session->modelPath() != modelFile) {
        session.reset();
        auto s = std::make_unique<onnx::Session>();
        const int threads = std::clamp(QThread::idealThreadCount() - 1, 1, 8);
        if (!s->open(modelFile, threads, &p.error))
            return p;
        session = std::move(s);
    }
    // Taille d'entrée : celle imposée par le modèle si elle est fixe, sinon celle du préréglage.
    int w = model.size, h = model.size;
    const QVector<qint64> shape = session->inputShape();
    if (shape.size() == 4) {
        if (shape[2] > 0)
            h = int(shape[2]);
        if (shape[3] > 0)
            w = int(shape[3]);
    }
    const std::vector<float> input = matting::preprocess(image, w, h, model.mean, model.std);
    std::vector<float> output;
    QVector<qint64> outShape;
    if (!session->run(input, {1, 3, h, w}, &output, &outShape, &p.error))
        return p;
    // Première carte de la sortie (1×1×H×W pour ces modèles).
    int oh = h, ow = w;
    if (outShape.size() >= 2) {
        oh = int(outShape[outShape.size() - 2]);
        ow = int(outShape[outShape.size() - 1]);
    }
    if (oh <= 0 || ow <= 0 || size_t(oh) * ow > output.size()) {
        p.error = QObject::tr("Sortie du modèle inattendue.");
        return p;
    }
    p.mask = matting::maskFromOutput(output.data(), ow, oh, model.sigmoid, image.size());
    p.milliseconds = timer.elapsed();
    return p;
}

void releaseModel()
{
    QMutexLocker lock(&sessionMutex());
    cachedSession().reset();
}

} // namespace mt::removebg
