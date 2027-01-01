#include "services/media/WorkCoverStorage.h"
#include "services/media/SpineThumbnail.h"

#include "database/SqliteConnection.h"
#include "database/Transaction.h"
#include "database/ResourceJournal.h"
#include "database/repositories/WorkRepository.h"

#include "ManagedImages_p.h"
#include "settings/Paths.h"
#include <QCache>
#include <QCryptographicHash>
#include <QMutex>
#include <QCoreApplication>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QTemporaryFile>
#include <QUuid>
#include <QPainter>
#include <QSaveFile>
#include <QUrl>
#include <algorithm>

namespace darkeye {

QImage imageForJpeg(const QImage &image)
{
    if (!image.hasAlphaChannel())
        return image;
    QImage flattened(image.size(), QImage::Format_RGB32);
    flattened.fill(Qt::white);
    QPainter painter(&flattened);
    painter.drawImage(0, 0, image);
    return flattened;
}

namespace media {
namespace {
QMutex mutex;
// Keep provenance outside image directories so snapshots and image audits
// never mistake these records for resources. No plaintext paths are stored.
QCache<QString, QByteArray> transientRecords(2048);

QString recordPath(const QString &absolutePath)
{
    const auto root = settings::Paths().dataDirectory();
    if (root.isEmpty()) return {};
    const auto key = QString::fromLatin1(QCryptographicHash::hash(
        absolutePath.toUtf8(), QCryptographicHash::Sha256).toHex());
    return QDir(root).filePath(QStringLiteral("image-ownership/%1/%2").arg(key.left(2), key.mid(2)));
}

QByteArray fingerprint(const QFileInfo &file, const QByteArray &digest)
{
    // A replacement at the same path may even have identical bytes.
    const auto birth = file.birthTime();
    if (digest.size() != 32 || !file.isFile() || file.isSymLink()) return {};
    return digest.toHex() + ':' + QByteArray::number(birth.isValid() ? birth.toMSecsSinceEpoch() : -1);
}
}

QByteArray imageDigest(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || file.error() != QFile::NoError)
        return {};
    return hash.result();
}

void recordCreation(const QString &path, const QByteArray &digest)
{
    QMutexLocker lock(&mutex);
    const QFileInfo file(path);
    const auto key = file.absoluteFilePath();
    const auto value = fingerprint(file, digest);
    const auto name = recordPath(key);
    transientRecords.remove(key);
    if (!name.isEmpty() && !value.isEmpty() && QDir().mkpath(QFileInfo(name).absolutePath())) {
        QSaveFile record(name);
        if (record.open(QIODevice::WriteOnly) && record.write(value) == value.size() && record.commit())
            return;
    }
    // A read-only data directory still permits rollback within this session.
    if (!value.isEmpty()) transientRecords.insert(key, new QByteArray(value));
}

bool ownsImage(const QString &path)
{
    QMutexLocker lock(&mutex);
    const QFileInfo file(path);
    const auto key = file.absoluteFilePath();
    const auto fallback = transientRecords.object(key);
    QByteArray expected;
    if (fallback) {
        expected = *fallback;
    } else {
        QFile record(recordPath(key));
        if (record.fileName().isEmpty() || !record.open(QIODevice::ReadOnly)) return false;
        expected = record.read(128);
    }
    return !expected.isEmpty() && expected == fingerprint(file, imageDigest(path));
}

void forgetImage(const QString &path)
{
    QMutexLocker lock(&mutex);
    const auto key = QFileInfo(path).absoluteFilePath();
    transientRecords.remove(key);
    const auto name = recordPath(key);
    if (!name.isEmpty()) QFile::remove(name);
}

void cleanImage(QSqlDatabase database, const QString &name, const QString &coverDirectory,
                const QString &fanartDirectory, ImageRoot root, QStringList &warnings)
{
    if (name.isEmpty()) return;
    const auto &directory = root == ImageRoot::Cover ? coverDirectory : fanartDirectory;
    const QFileInfo target(QDir(directory).filePath(name));
    if (!target.exists() && !target.isSymLink()) return;
    if (QDir::isAbsolutePath(name) || QDir::fromNativeSeparators(name).split(u'/').contains("..")
        || !isManagedImagePath(directory, target.absoluteFilePath())) {
        warnings.append(QStringLiteral("保留库藏目录外或链接资源：%1").arg(name));
        return;
    }

    // Serialize the reference check and unlink against other SQLite writers.
    Transaction lock(database, Transaction::Mode::Immediate);
    QString error;
    if (!lock.isActive(&error)) {
        warnings.append(error);
        return;
    }
    const auto referenced = WorkRepository(database).referencesImageFile(
        target.absoluteFilePath(), coverDirectory, fanartDirectory, 0, &error);
    if (!referenced) warnings.append(error);
    else if (!*referenced) {
        const auto path = target.absoluteFilePath();
        if (!ownsImage(path))
            warnings.append(QStringLiteral("保留来源不明或内容已变更的图片：%1").arg(path));
        else if (!QFile::remove(path))
            warnings.append(QStringLiteral("无法删除图片：%1").arg(path));
        else
            forgetImage(path);
    }
}

bool streamCopy(QFile &source, QFileDevice &target)
{
    while (!source.atEnd()) {
        const QByteArray bytes = source.read(65536);
        if (bytes.isEmpty() || target.write(bytes) != bytes.size()) return false;
    }
    return source.error() == QFileDevice::NoError;
}

} // namespace media

bool createCoverJpeg(const QString &directory, const QString &targetPath, const QImage &image)
{
    if (!isManagedImagePath(directory, targetPath) || !QDir().mkpath(directory)) return false;
    QTemporaryFile staged(QDir(directory).filePath(QStringLiteral(".import-XXXXXX")));
    if (!staged.open() || !image.save(&staged, "JPEG", 90) || !staged.flush()) return false;
    staged.close();
    const auto digest = media::imageDigest(staged.fileName());
    if (digest.isEmpty() || !staged.rename(targetPath)) return false;
    staged.setAutoRemove(false);
    media::recordCreation(targetPath, digest);
    return true;
}

bool rollbackCreatedImage(const QString &path)
{
    if (!media::ownsImage(path) || !QFile::remove(path)) return false;
    media::forgetImage(path);
    return true;
}

static bool writeJpeg(const QFileInfo &sourceInfo, QFileDevice &target,
                      const QString &purpose, QString *errorMessage)
{
    QImageReader reader(sourceInfo.absoluteFilePath());
    const bool sourceIsJpeg = reader.format() == QByteArrayLiteral("jpeg");
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "无法读取%1：%2").arg(purpose, reader.errorString());
        return false;
    }
    bool written = false;
    if (sourceIsJpeg)
    {
        // Match Python's rename_save_image(): retain JPEG bytes rather than
        // introducing another lossy generation on every import.
        QFile source(sourceInfo.absoluteFilePath());
        if (!source.open(QIODevice::ReadOnly))
        {
            if (errorMessage != nullptr)
                *errorMessage = source.errorString();
            return false;
        }
        written = media::streamCopy(source, target);
    }
    else
        written = imageForJpeg(image).save(&target, "JPEG", 92);
    if (!written || !target.flush())
    {
        if (errorMessage) *errorMessage = target.errorString();
        return false;
    }
    return true;
}

bool importJpeg(const QString &managedDirectory, const QString &sourcePath,
                const QString &fileName, const QString &purpose, QString *relativePath,
                QString *errorMessage, bool createNew)
{
    if (relativePath == nullptr)
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "未提供%1保存结果").arg(purpose);
        return false;
    }
    relativePath->clear();
    if (sourcePath.isEmpty())
        return true;

    QString safeName = fileName.trimmed();
    for (const QChar character : QStringLiteral("\\/:*?\"<>|"))
        safeName.replace(character, QChar('_'));
    if (!safeName.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive))
        safeName += QStringLiteral(".jpg");
    if (safeName == QStringLiteral(".jpg"))
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "%1文件名不能为空").arg(purpose);
        return false;
    }

    const QDir directory(managedDirectory);
    const QFileInfo requested(directory.filePath(safeName));
    if (createNew && (requested.exists() || requested.isSymLink()))
        safeName = QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".jpg");
    const QString targetPath = directory.filePath(safeName);
    if (!isManagedImagePath(managedDirectory, targetPath)) {
        if (errorMessage) *errorMessage = QStringLiteral("无效的图片路径：%1").arg(targetPath);
        return false;
    }
    const QFileInfo sourceInfo(sourcePath);
    const QFileInfo targetInfo(targetPath);
    // Match Python's rename_save_image(): submitting metadata or name edits must not
    // rewrite an avatar that is already stored under the requested managed path.  Apart
    // from doing unnecessary lossy JPEG recompression, replacing the file can fail with
    // "Access is denied" on Windows while the preview still has the image open.
    if (sourceInfo.exists() && targetInfo.exists() &&
        sourceInfo.canonicalFilePath() == targetInfo.canonicalFilePath())
    {
        *relativePath = safeName;
        return true;
    }

    if (!QDir().mkpath(managedDirectory))
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "无法创建%1目录：%2").arg(purpose, managedDirectory);
        return false;
    }

    QTemporaryFile target(directory.filePath(QStringLiteral(".import-XXXXXX")));
    if (!target.open())
    {
        if (errorMessage != nullptr)
            *errorMessage = target.errorString();
        return false;
    }
    if (!writeJpeg(sourceInfo, target, purpose, errorMessage)) return false;
    target.close();
    if (createNew || !targetInfo.exists())
    {
        const auto digest = media::imageDigest(target.fileName());
        if (!target.rename(targetPath))
        {
            if (errorMessage) *errorMessage = target.errorString();
            return false;
        }
        target.setAutoRemove(false);
        media::recordCreation(targetPath, digest);
    }
    else
    {
        QFile staged(target.fileName());
        QSaveFile output(targetPath);
        if (!staged.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)
            || !media::streamCopy(staged, output) || !output.commit())
        {
            if (errorMessage) *errorMessage = output.errorString();
            return false;
        }
    }
    *relativePath = safeName;
    return true;
}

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
static bool commitCover(Transaction &transaction, ResourceJournal &journal, const QDir &covers,
                        const QFileInfo &target, QString *errorMessage)
{
    const QString targetPath = target.absoluteFilePath();
    const bool exists = target.exists();
    const QString backupPath = journal.filePath("0.old");
    const QString stagedPath = journal.filePath("0");
    if (!journal.isValid() || (exists && !QFile::copy(targetPath, backupPath))) {
        *errorMessage = QStringLiteral("无法暂存封面：%1").arg(targetPath);
        return false;
    }
    if (!journal.add("workcovers", covers.relativeFilePath(targetPath), targetPath, stagedPath, errorMessage)
        || !journal.prepare(errorMessage, false)) {
        if (errorMessage->isEmpty()) *errorMessage = QStringLiteral("无法暂存封面：%1").arg(targetPath);
        return false;
    }
    const auto replaceFile = [](const QString &sourcePath, const QString &destination, QDateTime previous = {}) {
        QFile source(sourcePath);
        QSaveFile output(destination);
        if (!source.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)
            || !media::streamCopy(source, output) || !output.flush()) return false;
        // All file-backed thumbnail keys include milliseconds and size. Advance the
        // timestamp even for successive equal-sized updates in one clock tick.
        if (previous.isValid()
            && !output.setFileTime(std::max(previous.addMSecs(1), QDateTime::currentDateTimeUtc()),
                                   QFileDevice::FileModificationTime)) return false;
        return output.commit();
    };
    const bool owned = !exists || media::ownsImage(targetPath);
    if (!(exists ? replaceFile(stagedPath, targetPath, target.lastModified()) : QFile::copy(stagedPath, targetPath))) {
        *errorMessage = QStringLiteral("无法写入封面：%1").arg(targetPath);
        return false;
    }
    if (transaction.commit()) {
        if (owned) media::recordCreation(targetPath, media::imageDigest(stagedPath));
        return true;
    }
    *errorMessage = transaction.errorString();
    if (!(exists ? replaceFile(backupPath, targetPath) : QFile::remove(targetPath))) {
        journal.preserve();
        *errorMessage += QStringLiteral("；图片回滚失败，恢复记录：%1").arg(journal.filePath("operation.json"));
    }
    return false;
}

bool media::replaceOriginalCover(QSqlDatabase database, Transaction &transaction, qint64 workId,
                                 const QString &directory, const QString &name, const QString &source,
                                 QString *error)
{
    const QDir covers(directory);
    const QFileInfo target(covers.absoluteFilePath(name));
    if (target.fileName() != name || !isManagedImagePath(directory, target.absoluteFilePath())) {
        *error = QStringLiteral("无效的封面路径：%1").arg(name);
        return false;
    }
    const auto shared = WorkRepository(database).referencesImageFile(
        target.absoluteFilePath(), directory, {}, 0, error, workId);
    if (!shared) return false;
    if (*shared) {
        *error = QStringLiteral("其他资源仍引用此封面：%1").arg(name);
        return false;
    }
    ResourceJournal journal(database);
    QFile staged(journal.filePath("0"));
    if (!journal.isValid() || !staged.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *error = QStringLiteral("无法暂存封面：%1").arg(name);
        return false;
    }
    if (!writeJpeg(QFileInfo(source), staged, QStringLiteral("封面"), error)) return false;
    staged.close();
    DatabaseChanges::record(database, ResourcesChanged, workId);
    return commitCover(transaction, journal, covers, target, error);
}

bool saveAlternateCover(const QString &databasePath, const QString &coverDirectory,
                        const Work &work, const QString &path, const QImage &image,
                        QString *errorMessage)
{
    const QDir covers(coverDirectory);
    const QFileInfo target(covers.absoluteFilePath(path));
    const QString targetPath = target.absoluteFilePath();
    if (!isManagedImagePath(coverDirectory, targetPath)) {
        *errorMessage = QStringLiteral("无效的封面路径：%1").arg(targetPath);
        return false;
    }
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
    if (exists) {
        const auto shared = WorkRepository(database).referencesImageFile(
            targetPath, coverDirectory, {}, work.id, errorMessage);
        if (!shared) return false;
        if (*shared) {
            *errorMessage = QStringLiteral("其他资源仍引用此封面：%1").arg(targetPath);
            return false;
        }
    }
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

    ResourceJournal journal(database);
    if (!journal.isValid()) {
        *errorMessage = QStringLiteral("无法暂存封面：%1").arg(targetPath);
        return false;
    }
    const bool jpeg = target.suffix().compare("jpg", Qt::CaseInsensitive) == 0;
    if (!image.save(journal.filePath("0"), jpeg ? "JPEG" : "PNG", jpeg ? 92 : -1)) {
        *errorMessage = QStringLiteral("无法暂存封面：%1").arg(targetPath);
        return false;
    }
    if (!commitCover(transaction, journal, covers, target, errorMessage)) return false;
    prepareSpineThumbnail(targetPath);
    return true;
}

} // namespace darkeye
