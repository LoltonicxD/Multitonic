#pragma once

#include "tools/audio/Dsp.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <functional>

// Catalogue des effets, générateurs et outils de l'éditeur audio. Chaque entrée décrit
// ses paramètres : la boîte de dialogue et les tests sont construits à partir de là.
namespace mt::audio::fx {

struct Param
{
    enum Kind { Number, Choice, Toggle, Text };
    QString key;
    QString label;
    Kind kind = Number;
    double min = 0, max = 1, def = 0;
    int decimals = 1;
    QString unit;
    QStringList choices;   // Choice : libellés (la valeur est l'index)
    QString defText;       // Text
    QString tip;
};

using Values = QVariantMap;

struct Context
{
    int rate = 44100;
    int channels = 2;              // canaux de la piste (générateurs)
    qint64 selectionFrames = 0;    // longueur de la sélection (générateurs)
    const dsp::NoiseProfile *noise = nullptr;
};

enum class Category { Volume, Filters, Dynamics, Restoration, TimePitch, Ambience, Channels, Generator };
QString categoryName(Category c);

struct Preset
{
    QString name;
    Values values;
};

struct Effect
{
    QString id;
    QString name;
    QString description;
    Category category = Category::Volume;
    QVector<Param> params;
    QVector<Preset> presets;
    std::function<Buffer(const Buffer &, const Values &, const Context &)> apply;
    bool changesLength = false;
    bool generator = false;
    bool needsNoiseProfile = false;
};

const QVector<Effect> &effects();
const Effect *find(const QString &id);
Values defaults(const Effect &e);
double number(const Values &v, const QString &key, double fallback = 0);
// Applique un effet avec des valeurs partielles (complétées par les valeurs par défaut).
Buffer run(const QString &id, const Buffer &in, const Values &values = {}, const Context &ctx = {});

} // namespace mt::audio::fx
