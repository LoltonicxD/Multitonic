#include "core/AppEvents.h"

namespace mt {

AppEvents *AppEvents::instance()
{
    static AppEvents events;
    return &events;
}

} // namespace mt
