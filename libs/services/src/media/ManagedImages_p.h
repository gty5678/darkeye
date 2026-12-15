#pragma once

#include <QStringList>
#include <QSqlDatabase>

class QFile;
class QFileDevice;

namespace darkeye::media {
bool streamCopy(QFile &source, QFileDevice &target);
// Only files actually published in this process are eligible for automatic removal.
void recordCreation(const QString &path, const QByteArray &digest);
QByteArray imageDigest(const QString &path);
enum class ImageRoot { Cover, Fanart };
void cleanImage(QSqlDatabase database, const QString &name, const QString &coverDirectory,
                const QString &fanartDirectory, ImageRoot root, QStringList &warnings);
}
