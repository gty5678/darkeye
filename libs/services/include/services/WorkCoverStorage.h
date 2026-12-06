#pragma once

#include <QString>

class QImage;

namespace darkeye {

struct Work;

QString alternateCoverPath(const Work &work, const QString &extension);
bool saveAlternateCover(const QString &databasePath, const QString &coverDirectory,
                        const Work &work, const QString &path, const QImage &image,
                        QString *errorMessage);

} // namespace darkeye
