#include "ui/components/FanartFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLockFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>

#include <utility>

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
    if (!QDir().mkpath(folder.absolutePath()))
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

    QSaveFile output(target.filePath());
    if (!output.open(QIODevice::WriteOnly))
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
    return output.commit() ? name : fail(output.errorString());
}

} // namespace darkeye::fanart
