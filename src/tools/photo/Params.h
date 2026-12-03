#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

// Description générique de réglages : sert aux calques de réglage, aux filtres et aux
// styles de calque. L'interface (ParamForm) construit ses contrôles à partir de ces
// descriptions, et les valeurs circulent dans une QVariantMap.
namespace mt::photo {

enum class ParamType {
    Int,      // curseur entier
    Double,   // curseur décimal (« decimals » chiffres)
    Bool,     // case à cocher
    Color,    // nuancier
    Choice,   // liste déroulante (valeur = index)
    Section,  // simple titre de section
    Levels,   // éditeur de niveaux (QVariantMap par canal)
    Curves,   // éditeur de courbes (QVariantMap par canal)
};

struct ParamDef
{
    QString key;
    QString label;
    ParamType type = ParamType::Int;
    double min = 0;
    double max = 100;
    QVariant def;
    QStringList choices;
    int decimals = 0;
    QString suffix;
    bool bipolar = false; // curseur centré sur 0

    static ParamDef integer(const QString &key, const QString &label, int min, int max, int def,
                            const QString &suffix = {})
    {
        ParamDef p;
        p.key = key;
        p.label = label;
        p.type = ParamType::Int;
        p.min = min;
        p.max = max;
        p.def = def;
        p.suffix = suffix;
        p.bipolar = min < 0 && max > 0;
        return p;
    }
    static ParamDef real(const QString &key, const QString &label, double min, double max, double def,
                         int decimals = 1, const QString &suffix = {})
    {
        ParamDef p = integer(key, label, 0, 0, 0, suffix);
        p.type = ParamType::Double;
        p.min = min;
        p.max = max;
        p.def = def;
        p.decimals = decimals;
        p.bipolar = min < 0 && max > 0;
        return p;
    }
    static ParamDef boolean(const QString &key, const QString &label, bool def)
    {
        ParamDef p;
        p.key = key;
        p.label = label;
        p.type = ParamType::Bool;
        p.def = def;
        return p;
    }
    static ParamDef color(const QString &key, const QString &label, const QColor &def)
    {
        ParamDef p;
        p.key = key;
        p.label = label;
        p.type = ParamType::Color;
        p.def = def;
        return p;
    }
    static ParamDef choice(const QString &key, const QString &label, const QStringList &choices, int def = 0)
    {
        ParamDef p;
        p.key = key;
        p.label = label;
        p.type = ParamType::Choice;
        p.choices = choices;
        p.def = def;
        return p;
    }
    static ParamDef section(const QString &label)
    {
        ParamDef p;
        p.label = label;
        p.type = ParamType::Section;
        return p;
    }
    static ParamDef special(const QString &key, ParamType type)
    {
        ParamDef p;
        p.key = key;
        p.type = type;
        return p;
    }
};

using ParamList = QVector<ParamDef>;

inline QVariantMap defaultsOf(const ParamList &defs)
{
    QVariantMap m;
    for (const ParamDef &d : defs)
        if (!d.key.isEmpty() && d.def.isValid())
            m.insert(d.key, d.def);
    return m;
}

// Valeur lue dans « params », ou la valeur par défaut de la description.
inline double num(const QVariantMap &params, const QString &key, double def = 0)
{
    auto it = params.constFind(key);
    return it == params.constEnd() ? def : it->toDouble();
}
inline bool flag(const QVariantMap &params, const QString &key, bool def = false)
{
    auto it = params.constFind(key);
    return it == params.constEnd() ? def : it->toBool();
}
inline QColor colorParam(const QVariantMap &params, const QString &key, const QColor &def = Qt::black)
{
    auto it = params.constFind(key);
    if (it == params.constEnd())
        return def;
    const QColor c = it->value<QColor>();
    return c.isValid() ? c : QColor(it->toString());
}

} // namespace mt::photo
