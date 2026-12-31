#pragma once

#include <QStringList>
#include <QSqlDatabase>

class QFile;
class QFileDevice;

namespace darkeye { class Transaction; }

namespace darkeye::media {
bool replaceOriginalCover(QSqlDatabase database, Transaction &transaction, qint64 workId,
                          const QString &directory, const QString &name, const QString &source,
                          QString *error);
bool streamCopy(QFile &source, QFileDevice &target);
// Only files actually published in this process are eligible for automatic removal.
void forgetImage(const QString &path);
void recordCreation(const QString &path, const QByteArray &digest);
QByteArray imageDigest(const QString &path);
enum class ImageRoot { Cover, Fanart };
void cleanImage(QSqlDatabase database, const QString &name, const QString &coverDirectory,
                const QString &fanartDirectory, ImageRoot root, QStringList &warnings);
}
