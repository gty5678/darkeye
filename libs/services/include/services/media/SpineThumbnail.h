#pragma once

#include <QImage>
#include <QString>

namespace darkeye {

// Called by background workers. A missing or stale disk entry is rebuilt atomically.
QImage loadSpineThumbnail(const QString &sourcePath, const QString &cacheDirectory);
void ensureSpineThumbnail(const QString &sourcePath, const QString &cacheDirectory);
void prepareSpineThumbnail(const QString &sourcePath);
QString spineThumbnailDirectory();

} // namespace darkeye
