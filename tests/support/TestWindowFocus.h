#pragma once

#include <QApplication>

QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
inline void setActiveTestWindow(QWidget &window)
{
    // Deliver pending show/hide events before assigning Qt's active widget window.
    // QWidget::activateWindow() requests desktop focus, which synthetic input doesn't need.
    QCoreApplication::processEvents();
    QApplication::setActiveWindow(&window);
}
QT_WARNING_POP
