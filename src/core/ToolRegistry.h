#pragma once

#include "core/Tool.h"

#include <QStringList>

#include <memory>
#include <vector>

namespace mt {

// Rangement des outils par famille (accueil et menu latéral).
struct ToolCategory
{
    QString id;
    QString name;
    QString description;
    QString iconName;
};

class ToolRegistry
{
public:
    static ToolRegistry &instance();
    static void registerBuiltinTools();

    void add(std::unique_ptr<Tool> tool);
    const std::vector<std::unique_ptr<Tool>> &tools() const { return m_tools; }
    Tool *find(const QString &id) const;

    // Familles d'outils, dans l'ordre d'affichage.
    static QList<ToolCategory> categories();
    // Famille d'un outil (« other » si l'outil n'est rangé nulle part).
    static QString categoryOf(const QString &toolId);
    // Outils de la famille, dans l'ordre d'enregistrement.
    std::vector<Tool *> toolsIn(const QString &categoryId) const;

    // Favoris (épinglés en tête de l'accueil et du menu), mémorisés dans les réglages.
    static QStringList favorites();
    static bool isFavorite(const QString &toolId);
    static void setFavorite(const QString &toolId, bool favorite);

    // Recherche tolérante (majuscules, accents) dans le nom, la description et la famille.
    static bool matches(const Tool &tool, const QString &query);

private:
    std::vector<std::unique_ptr<Tool>> m_tools;
};

} // namespace mt
