#pragma once

#include <QString>

class QMainWindow;

namespace darkeye
{

void monitorExternalServices(QMainWindow &window, const QString &settingsFile);

} // namespace darkeye
