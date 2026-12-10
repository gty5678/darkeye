#pragma once

#include "settings/Paths.h"
#include <QSettings>

namespace darkeye::cover_maker {

inline QSettings upscaleSettings()
{
    return QSettings(settings::Paths().settingsFile(), QSettings::IniFormat);
}

} // namespace darkeye::cover_maker
