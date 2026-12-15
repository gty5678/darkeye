#include "services/media/FanartFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLockFile>
#include <QPainter>
#include <QRegularExpression>
#include <QTemporaryFile>
#include "services/media/WorkCoverStorage.h"
#include "database/ResourceJournal.h"

#include <utility>
#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace darkeye {
QString FanartEntry::resolvedPath(const QString &fanartDirectory,
                                  const QString &legacyCoverDirectory) const
{
    if (!localPath.isEmpty() && QFileInfo(localPath).isFile())
        return localPath;
    if (file.isEmpty() || QFileInfo(file).fileName() != file)
        return {};
    const QString fanartPath = QDir(fanartDirectory).filePath(file);
    if (QFileInfo(fanartPath).isFile())
        return fanartPath;
    if (legacyCoverDirectory.isEmpty())
        return {};
    const QString legacyPath = QDir(legacyCoverDirectory).filePath(file);
    return QFileInfo(legacyPath).isFile() ? legacyPath : QString();
}

}


namespace darkeye::fanart
{

QString filePrefix(const QString &serial)
{
    static const QRegularExpression forbidden(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
    QString stem = serial.trimmed().toUpper();
    stem.replace(forbidden, QStringLiteral("_"));
    return stem.isEmpty() ? QString{} : stem + QStringLiteral("-fanart-");
}

QString storeImage(const QString &directory, const QString &serial, qsizetype position,
                   const QString &source, QString *error, bool alreadyJpeg)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return QString{};
    };

    const QString prefix = filePrefix(serial);
    if (prefix.isEmpty())
        return fail(QCoreApplication::translate("Darkeye", "番号不能为空"));
    const QDir folder(directory);
    if (!isManagedImagePath(directory, folder.absoluteFilePath(prefix + "1.jpg"))
        || !QDir().mkpath(folder.absolutePath()))
        return fail(QCoreApplication::translate("Darkeye", "无法创建剧照目录：%1").arg(directory));

    QImage image;
    QFile jpeg(source);
    if (alreadyJpeg)
    {
        if (!jpeg.open(QIODevice::ReadOnly))
            return fail(jpeg.errorString());
    }
    else
    {
        QImageReader reader(source);
        reader.setAutoTransform(true);
        image = reader.read();
        if (image.isNull())
            return fail(QCoreApplication::translate("Darkeye", "无法读取剧照：%1").arg(reader.errorString()));
        if (image.hasAlphaChannel())
        {
            QImage flattened(image.size(), QImage::Format_RGB32);
            flattened.fill(Qt::white);
            QPainter painter(&flattened);
            painter.drawImage(0, 0, image);
            painter.end();
            image = std::move(flattened);
        }
    }

    // Keep allocation and publication together across editors and app instances.
    QLockFile lock(folder.filePath(QStringLiteral(".fanart-write.lock")));
    if (!lock.tryLock(1000))
        return fail(QCoreApplication::translate("Darkeye", "无法锁定剧照目录：%1").arg(directory));

    QString name;
    QFileInfo target;
    for (qsizetype number = position; ; ++number)
    {
        name = prefix + QString::number(number) + QStringLiteral(".jpg");
        target.setFile(folder.filePath(name));
        if (!target.exists() && !target.isSymLink())
            break;
    }

    QTemporaryFile output(folder.filePath(QStringLiteral(".import-XXXXXX")));
    if (!output.open())
        return fail(output.errorString());
    if (alreadyJpeg)
    {
        while (!jpeg.atEnd())
        {
            const QByteArray bytes = jpeg.read(64 * 1024);
            if (bytes.isEmpty())
                return fail(jpeg.errorString());
            if (output.write(bytes) != bytes.size())
                return fail(output.errorString());
        }
    }
    else if (!image.save(&output, "JPEG", 92))
    {
        return fail(QCoreApplication::translate("Darkeye", "剧照写入失败"));
    }
    if (!output.flush()) return fail(output.errorString());
    output.close();
    if (!output.rename(target.absoluteFilePath())) return fail(output.errorString());
    output.setAutoRemove(false);
    return name;
}

void sortNumberedEntries(const QString &serial, QList<FanartEntry> &entries)
{
    const QString prefix = fanart::filePrefix(serial);
    if (prefix.isEmpty())
        return;

    QList<qsizetype> positions;
    QList<std::pair<qlonglong, FanartEntry>> numbered;
    for (qsizetype index = 0; index < entries.size(); ++index)
    {
        const QString &file = entries.at(index).file;
        if (!file.startsWith(prefix) || !file.endsWith(QStringLiteral(".jpg")))
            continue;
        bool valid = false;
        const auto number = file.sliced(prefix.size(), file.size() - prefix.size() - 4)
                                .toLongLong(&valid);
        if (!valid || number <= 0)
            continue;
        positions.append(index);
        numbered.append({number, entries.at(index)});
    }
    std::stable_sort(numbered.begin(), numbered.end(), [](const auto &left, const auto &right) {
        return left.first < right.first;
    });
    for (qsizetype index = 0; index < positions.size(); ++index)
        entries[positions.at(index)] = numbered.at(index).second;
}

bool parseJson(const QString &json, QList<FanartEntry> *entries,
                                  QString *errorMessage)
{
    if (entries == nullptr)
        return false;
    entries->clear();
    if (json.trimmed().isEmpty())
        return true;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray())
    {
        if (errorMessage != nullptr)
            *errorMessage =
                parseError.error == QJsonParseError::NoError
                    ? QCoreApplication::translate("Darkeye", "剧照 JSON 无效：根节点必须是数组")
                    : QCoreApplication::translate("Darkeye", "剧照 JSON 无效：%1").arg(parseError.errorString());
        return false;
    }
    for (const QJsonValue &value : document.array())
    {
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        const FanartEntry entry{object.value(QStringLiteral("url")).toString().trimmed(),
                                object.value(QStringLiteral("file")).toString().trimmed(),
                                {}, object.value(QStringLiteral("id")).toInteger()};
        if (!entry.url.isEmpty() || !entry.file.isEmpty())
            entries->append(entry);
    }
    return true;
}

QString toJson(const QList<FanartEntry> &entries)
{
    QJsonArray array;
    for (const FanartEntry &entry : entries)
    {
        const QString url = entry.url.trimmed();
        const QString file = entry.file.trimmed();
        if (url.isEmpty() && file.isEmpty())
            continue;
        QJsonObject object;
        if (entry.id > 0)
            object.insert(QStringLiteral("id"), entry.id);
        object.insert(QStringLiteral("url"), url);
        object.insert(QStringLiteral("file"), file);
        array.append(object);
    }
    return array.isEmpty() ? QString()
                           : QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

bool finalize(const QString &directory, const QString &serialNumber, const QList<FanartEntry> &entries,
              const QSet<QString> &stagedJpegs, QList<FanartEntry> *finalEntries,
              QStringList *createdFiles, QString *errorMessage)
{
    if (finalEntries == nullptr || createdFiles == nullptr)
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "未提供剧照保存结果");
        return false;
    }
    finalEntries->clear();
    createdFiles->clear();
    if (serialNumber.trimmed().isEmpty())
    {
        if (errorMessage)
            *errorMessage = QCoreApplication::translate("Darkeye", "番号不能为空");
        return false;
    }

    for (qsizetype index = 0; index < entries.size(); ++index)
    {
        FanartEntry entry = entries.at(index);
        entry.url = entry.url.trimmed();
        entry.file = entry.file.trimmed();
        entry.localPath = entry.localPath.trimmed();
        if (!entry.localPath.isEmpty())
        {
            const QString name = fanart::storeImage(directory, serialNumber, index + 1,
                                                    entry.localPath, errorMessage,
                                                    stagedJpegs.contains(entry.localPath));
            if (name.isEmpty())
            {
                for (const QString &created : std::as_const(*createdFiles))
                    if (!QFile::remove(created) && errorMessage)
                        *errorMessage += QStringLiteral("；无法删除：%1").arg(created);
                finalEntries->clear();
                createdFiles->clear();
                return false;
            }
            createdFiles->append(QDir(directory).filePath(name));
            entry.file = name;
            entry.localPath.clear();
        }
        if (!entry.url.isEmpty() || !entry.file.isEmpty())
            finalEntries->append(entry);
    }
    return true;
}

} // namespace darkeye::fanart
