#pragma once

#include "tools/editor/ColorGrade.h"

#include <QImage>
#include <QString>
#include <QVector>

#include <memory>

namespace mt::editor {

// LUT 3D au format Adobe/Resolve « .cube ».
// Ordre des données : le rouge varie le plus vite, puis le vert, puis le bleu.
class CubeLut
{
public:
    bool isValid() const { return m_size >= 2 && m_data.size() == m_size * m_size * m_size * 3; }
    int size() const { return m_size; }
    QString title() const { return m_title; }

    bool load(const QString &path, QString *error = nullptr);
    bool parse(const QByteArray &text, QString *error = nullptr);
    QByteArray toCube() const;
    bool save(const QString &path) const;

    // Interpolation trilinéaire.
    Rgb sample(Rgb c) const;
    // Applique la LUT à une image (RGBA8888 / RGBX8888 / RGB32), en parallèle.
    void applyTo(QImage &image) const;

    // Échantillonne un traitement complet dans une LUT (pour FFmpeg « lut3d » et l'aperçu).
    static CubeLut bake(const ColorProcessor &processor, int size = 33, const QString &title = {});
    static CubeLut identity(int size = 2);

    // LUT externes chargées une seule fois (clé : chemin + date de modification).
    static std::shared_ptr<const CubeLut> cached(const QString &path);

private:
    int m_size = 0;
    QString m_title;
    QVector<float> m_data;
    float m_domainMin[3] = {0, 0, 0};
    float m_domainMax[3] = {1, 1, 1};
};

// LUT 3D prête à l'emploi pour un réglage de couleur, ou nullptr si le réglage est neutre.
std::shared_ptr<const CubeLut> bakeGrade(const ColorGrade &grade, int size = 33);

} // namespace mt::editor
