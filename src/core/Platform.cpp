#include "core/Platform.h"

#include <QAbstractScrollArea>
#include <QObject>
#include <QScroller>
#include <QScrollerProperties>
#include <QtGlobal>

namespace mt::platform {

bool isMobile()
{
#ifdef Q_OS_ANDROID
    return true;
#else
    static const bool forced = qEnvironmentVariableIntValue("MULTITONIC_MOBILE") == 1;
    return forced;
#endif
}

bool canRunExternalTools()
{
#ifdef Q_OS_ANDROID
    return false;
#else
    return true;
#endif
}

double fontScale()
{
#ifdef Q_OS_ANDROID
    // Qt Widgets sur Android : 10 pt = 10 dp, bien trop petit pour un téléphone (texte courant ≈ 14 sp).
    return 1.4;
#else
    return 1.0;
#endif
}

void enableTouchScrolling(QAbstractScrollArea *area)
{
    if (!area || !isMobile())
        return;
#ifdef Q_OS_ANDROID
    const auto gesture = QScroller::TouchGesture;
#else
    const auto gesture = QScroller::LeftMouseButtonGesture; // essai à la souris (MULTITONIC_MOBILE=1)
#endif
    QScroller::grabGesture(area->viewport(), gesture);
    QScrollerProperties props = QScroller::scroller(area->viewport())->scrollerProperties();
    // Pas de rebond horizontal sur les pages qui tiennent en largeur.
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
                          QVariant::fromValue(QScrollerProperties::OvershootAlwaysOff));
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
                          QVariant::fromValue(QScrollerProperties::OvershootWhenScrollable));
    QScroller::scroller(area->viewport())->setScrollerProperties(props);
}

QString desktopOnlyMessage()
{
    return QObject::tr("Disponible sur ordinateur uniquement");
}

} // namespace mt::platform
