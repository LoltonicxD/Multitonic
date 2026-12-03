#pragma once

#include "tools/photo/Params.h"

#include <QImage>

// Filtres destructifs (menu Filtre et commandes automatiques du menu Image).
namespace mt::photo {

struct FilterInfo
{
    QString key;
    QString name;
    QString category;
};
QVector<FilterInfo> filterKinds();
QString filterName(const QString &key);
ParamList filterParams(const QString &key);
// Vrai si le filtre s'applique sans dialogue (aucun réglage).
bool filterIsInstant(const QString &key);

struct FilterContext
{
    QColor foreground = Qt::black;
    QColor background = Qt::white;
    quint32 seed = 1;
};

// Applique le filtre à une image ARGB32 prémultipliée et renvoie le résultat (même taille).
QImage applyFilter(const QString &key, const QImage &image, const QVariantMap &params, const FilterContext &ctx = {});

} // namespace mt::photo
