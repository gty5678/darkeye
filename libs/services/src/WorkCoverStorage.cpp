#include "services/WorkCoverStorage.h"
#include "services/SpineThumbnail.h"

#include "database/SqliteConnection.h"
#include "database/Transaction.h"
#include "database/repositories/WorkRepository.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUrl>

namespace darkeye {

QString alternateCoverPath(const Work &work, const QString &extension)
{
    const QString originalPath = work.imageUrl.trimmed();
    const QUrl url(originalPath);
    const QFileInfo original(url.isLocalFile() ? url.toLocalFile() : originalPath);
    QString baseName = original.completeBaseName();
    if (baseName.isEmpty())
    {
        baseName = work.serialNumber;
        for (const QChar character : QStringLiteral("\\/:*?\"<>|"))
            baseName.replace(character, QChar('_'));
    }
    return QDir::cleanPath(original.dir().filePath(baseName + QStringLiteral("-upscale.") + extension));
}
bool saveAlternateCover(const QString &databasePath, const QString &coverDirectory,
                        const Work &work, const QString &path, const QImage &image,
                        QString *errorMessage)
{
    const QDir covers(coverDirectory);
    const QFileInfo target(covers.absoluteFilePath(path));
    const QString targetPath = target.absoluteFilePath();
    const QString currentPath = QDir::cleanPath(covers.absoluteFilePath(work.image2Url.trimmed()));
    SqliteConnection connection;
    if (!connection.open(databasePath, false, errorMessage))
        return false;
    const QSqlDatabase database = connection.database();
    Transaction transaction(database);
    if (!transaction.isActive())
    {
        *errorMessage = transaction.errorString();
        return false;
    }
    if (!WorkRepository(database).updateCustomCover(work, path, errorMessage))
        return false;

    const bool exists = target.exists();
    if (target.isSymLink() || (exists && (!target.isFile() || targetPath != currentPath)))
    {
        *errorMessage = QCoreApplication::translate("Darkeye", "同名文件已存在：%1").arg(targetPath);
        return false;
    }
    if (!QDir().mkpath(target.absolutePath()))
    {
        *errorMessage = QCoreApplication::translate("Darkeye", "无法创建封面目录：%1").arg(target.absolutePath());
        return false;
    }

    QTemporaryDir backup;
    const QString backupPath = backup.filePath(target.fileName());
    if (exists && (!backup.isValid() || !QFile::copy(targetPath, backupPath)))
    {
        *errorMessage = QCoreApplication::translate("Darkeye", "无法备份现有的自制封面");
        return false;
    }

    const bool jpeg = target.suffix() == QStringLiteral("jpg");
    QSaveFile output(targetPath);
    if (!output.open(QIODevice::WriteOnly)
        || !image.save(&output, jpeg ? "JPEG" : "PNG", jpeg ? 92 : -1)
        || !output.commit())
    {
        *errorMessage = output.error() == QFileDevice::NoError
            ? QCoreApplication::translate("Darkeye", "无法写入封面：%1").arg(targetPath)
            : output.errorString();
        return false;
    }
    if (transaction.commit()) {
        prepareSpineThumbnail(targetPath);
        return true;
    }

    *errorMessage = transaction.errorString();
    if (!QFile::remove(targetPath) || (exists && !QFile::copy(backupPath, targetPath))) {
        *errorMessage += QCoreApplication::translate("Darkeye", "；图片回滚失败：%1").arg(targetPath);
        if (exists) {
            backup.setAutoRemove(false);
            *errorMessage += QCoreApplication::translate("Darkeye", "；原图备份：%1").arg(backupPath);
        }
    }
    return false;
}

} // namespace darkeye
