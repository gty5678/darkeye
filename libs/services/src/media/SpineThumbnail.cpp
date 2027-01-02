#include "services/media/SpineThumbnail.h"
#include "settings/Paths.h"
#include "domain/DvdCaseSize.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QThreadPool>

namespace darkeye {

QString spineThumbnailDirectory()
{
    return QDir(settings::Paths().cacheDirectory()).filePath(QStringLiteral("dvd-spines-v2"));
}

static QImage readOrPrepare(const QString &sourcePath, const QString &cacheDirectory, bool needImage)
{
    if (sourcePath.isEmpty()) return {};
    const QFileInfo source(sourcePath);
    if (!source.isFile()) return {};
    const bool single = dvd_scene::isFc2Cover(source.fileName());
    const auto hash = QCryptographicHash::hash(source.absoluteFilePath().toUtf8() + (single ? "|single" : ""),
                                                QCryptographicHash::Sha256).toHex();
    const QDir dir(cacheDirectory);
    const QString path = dir.filePath(QString::fromLatin1(hash) + QStringLiteral(".spine"));
    const qint64 modified = source.lastModified().toMSecsSinceEpoch();
    const qint64 size = source.size();
    QFile cached(path);
    if (cached.open(QIODevice::ReadOnly)) {
        QDataStream header(&cached);
        qint64 storedTime = 0, storedSize = 0;
        header >> storedTime >> storedSize;
        if (header.status() == QDataStream::Ok && storedTime == modified && storedSize == size) {
            if (!needImage && cached.bytesAvailable() > 0) return {};
            QImage image;
            if (image.load(&cached, "PNG")) return image;
        }
        cached.close();
    }

    QImageReader reader(sourcePath);
    const QSize original = reader.size();
    if (!original.isValid()) return {};
    reader.setAutoTransform(true);
    reader.setScaledSize(original.scaled(128, 128, Qt::KeepAspectRatio));
    const QImage sleeve = reader.read();
    if (sleeve.isNull()) return {};
    const auto upright = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)
        ? original.transposed() : original;
    const auto sizeClass = single ? dvd_scene::CaseSize::Single : dvd_scene::caseSizeFor(upright.width(), upright.height());
    const int width = qMax(1, qRound(sleeve.width() * dvd_scene::spineFraction(sizeClass)));
    const QImage spine = sleeve.copy((sleeve.width() - width) / 2, 0, width, sleeve.height());
    QSaveFile output(path);
    if (dir.mkpath(QStringLiteral(".")) && output.open(QIODevice::WriteOnly)) {
        QDataStream header(&output);
        header << modified << size;
        if (header.status() == QDataStream::Ok && spine.save(&output, "PNG"))
            output.commit();
    }
    return spine;
}

QImage loadSpineThumbnail(const QString &sourcePath, const QString &cacheDirectory)
{
    return readOrPrepare(sourcePath, cacheDirectory, true);
}

void ensureSpineThumbnail(const QString &sourcePath, const QString &cacheDirectory)
{
    readOrPrepare(sourcePath, cacheDirectory, false);
}

void prepareSpineThumbnail(const QString &sourcePath)
{
    if (sourcePath.isEmpty()) return;
    const QString directory = spineThumbnailDirectory();
    QThreadPool::globalInstance()->start([sourcePath, directory] {
        ensureSpineThumbnail(sourcePath, directory);
    }, -1);
}

} // namespace darkeye
