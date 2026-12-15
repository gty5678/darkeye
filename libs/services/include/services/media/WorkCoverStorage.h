#pragma once

#include <QString>

class QImage;

namespace darkeye {

struct Work;

bool importJpeg(const QString &managedDirectory, const QString &sourcePath,
                const QString &fileName, const QString &purpose, QString *relativePath,
                QString *errorMessage, bool createNew);
QImage imageForJpeg(const QImage &image);

QString alternateCoverPath(const Work &work, const QString &extension);
bool saveAlternateCover(const QString &databasePath, const QString &coverDirectory,
                        const Work &work, const QString &path, const QImage &image,
                        QString *errorMessage);

} // namespace darkeye
