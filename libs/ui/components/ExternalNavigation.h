#pragma once

#include <QString>

#include <functional>

class QWidget;

namespace darkeye
{

class ThemeService;

QWidget *createExternalNavigation(QWidget *parent, std::function<QString()> currentSerialNumber,
                                  ThemeService *themes = nullptr);

}
