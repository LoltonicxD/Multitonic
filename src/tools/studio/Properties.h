#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QString>
#include <QVariant>
#include <QVariantMap>
#include <QWidget>

class QFormLayout;

namespace mt::studio {

// Description déclarative d'un réglage (source, filtre…), à la manière des « propriétés » d'OBS :
// l'interface est générée automatiquement par PropertiesView.
struct Property
{
    enum Type { Bool, Int, Double, Slider, Text, MultilineText, Path, Color, Font, List, Info, Button };

    QString key;
    QString label;
    Type type = Text;
    QVariant defaultValue;
    double min = 0;
    double max = 100;
    double step = 1;
    QString suffix;
    QList<QPair<QString, QVariant>> options; // List : libellé, valeur
    QString fileFilter;                       // Path : filtre de la boîte de dialogue
    bool directory = false;                   // Path : dossier
    bool editableList = false;                // List : saisie libre possible
    QString tooltip;
    QString visibleIfKey;                     // affiché seulement si ce réglage…
    QVariant visibleIfValue;                  // …vaut cette valeur

    static Property boolean(const QString &key, const QString &label, bool def);
    static Property integer(const QString &key, const QString &label, int def, int min, int max,
                            const QString &suffix = {});
    static Property number(const QString &key, const QString &label, double def, double min, double max,
                           double step, const QString &suffix = {});
    static Property slider(const QString &key, const QString &label, double def, double min, double max,
                           double step = 1, const QString &suffix = {});
    static Property text(const QString &key, const QString &label, const QString &def = {});
    static Property multiline(const QString &key, const QString &label, const QString &def = {});
    static Property path(const QString &key, const QString &label, const QString &filter, bool directory = false);
    static Property color(const QString &key, const QString &label, const QColor &def);
    static Property font(const QString &key, const QString &label, const QString &def);
    static Property list(const QString &key, const QString &label, const QList<QPair<QString, QVariant>> &options,
                         const QVariant &def);
    static Property info(const QString &text);

    Property &when(const QString &k, const QVariant &v)
    {
        visibleIfKey = k;
        visibleIfValue = v;
        return *this;
    }
    Property &tip(const QString &t)
    {
        tooltip = t;
        return *this;
    }
};

using PropertyList = QList<Property>;

// Complète « values » avec les valeurs par défaut manquantes.
QVariantMap withDefaults(const PropertyList &props, const QVariantMap &values);

// Formulaire généré : chaque modification émet valueChanged (et changed avec la carte complète).
class PropertiesView : public QWidget
{
    Q_OBJECT
public:
    explicit PropertiesView(QWidget *parent = nullptr);
    void setProperties(const PropertyList &props, const QVariantMap &values);
    QVariantMap values() const { return m_values; }

signals:
    void valueChanged(const QString &key, const QVariant &value);
    void changed(const QVariantMap &values);

private:
    void rebuild();
    void updateVisibility();
    void set(const QString &key, const QVariant &value);

    PropertyList m_props;
    QVariantMap m_values;
    QFormLayout *m_form = nullptr;
    QList<QPair<QWidget *, QWidget *>> m_rows; // libellé, éditeur (par propriété)
};

} // namespace mt::studio
