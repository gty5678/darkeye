#include "FontDownload.h"
#include "ResourceDownload.h"

#include <QtCore/private/qzipreader_p.h>

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QRawFont>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>

namespace darkeye {
namespace {

constexpr qint64 maxArchive = 40 * 1024 * 1024;
constexpr qint64 maxFont = 10 * 1024 * 1024;

QStringList fontNames()
{
    QStringList names;
    for (const auto *family : {"Sans", "SansSC", "SansTC", "SansJP", "SansKR", "Mono"})
        for (const auto *weight : {"Regular", "Bold"})
            names << QStringLiteral("IBMPlex%1-%2.otf").arg(QLatin1String(family), QLatin1String(weight));
    return names;
}

bool unpack(const QByteArray &archive, const QDir &staging)
{
    QBuffer buffer;
    buffer.setData(archive);
    if (!buffer.open(QIODevice::ReadOnly)) return false;
    QZipReader zip(&buffer);
    const auto entries = zip.fileInfoList();
    if (zip.status() != QZipReader::NoError || entries.size() > 64) return false;

    const QStringList names = fontNames();
    QSet<QString> seen;
    qint64 remaining = 48 * 1024 * 1024;
    const QString prefix = QStringLiteral("IBM-Plex/");
    for (const auto &entry : entries) {
        // Only extract the twelve known files. Ignore Finder metadata and licenses.
        QString name = entry.filePath;
        if (name.startsWith(prefix)) name.remove(0, prefix.size());
        if (!names.contains(name)) continue;
        if (!entry.isFile || entry.isSymLink || entry.isDir || seen.contains(name)
            || entry.size <= 0 || entry.size > maxFont || entry.size > remaining)
            return false;
        remaining -= entry.size;
        const auto data = zip.fileData(entry.filePath);
        if (data.size() != entry.size) return false;
        const QRawFont font(data, 14);
        QString family = font.familyName();
        family.remove(QLatin1Char(' '));
        if (!font.isValid() || family != name.section(QLatin1Char('-'), 0, 0)
            || font.style() != QFont::StyleNormal
            || font.weight() != (name.endsWith(QStringLiteral("-Bold.otf")) ? QFont::Bold : QFont::Normal))
            return false;
        QFile file(staging.filePath(name));
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush())
            return false;
        seen.insert(name);
    }
    return seen.size() == names.size();
}

} // namespace

bool loadPlexFonts(const QString &directory)
{
    const QDir dir(directory);
    QList<int> registered;
    for (const auto &name : fontNames()) {
        const QFileInfo file(dir.filePath(name));
        if (file.isFile() && !file.isSymLink() && file.size() > 0 && file.size() <= maxFont) {
            const int id = QFontDatabase::addApplicationFont(file.absoluteFilePath());
            if (id >= 0) {
                registered << id;
                continue;
            }
        }
        for (int id : registered) QFontDatabase::removeApplicationFont(id);
        return false;
    }
    return true;
}

bool installPlexFonts(const QByteArray &archive, const QString &directory)
{
    if (archive.isEmpty() || archive.size() > maxArchive) return false;
    QTemporaryDir staging;
    if (!staging.isValid() || !unpack(archive, QDir(staging.path()))) return false;
    if (!QDir().mkpath(directory)) return false;
    for (const auto &name : fontNames()) {
        QFile source(staging.filePath(name));
        const QString target = QDir(directory).filePath(name);
        QSaveFile dest(target);
        if (QFileInfo(target).isSymLink() || !source.open(QIODevice::ReadOnly)
            || !dest.open(QIODevice::WriteOnly) || dest.write(source.readAll()) != source.size()
            || !dest.commit()) return false;
    }
    return loadPlexFonts(directory);
}

QString plexFontDirectory(const QString &dataDirectory)
{
    return QDir(dataDirectory).filePath(QStringLiteral("fonts/IBM-Plex"));
}

bool downloadPlexFonts(const QString &directory, QWidget *parent)
{
    const auto title = QCoreApplication::translate("Darkeye", "下载界面字体");
    QNetworkAccessManager network;
    const QUrl url(QStringLiteral("https://darkeye.win/data/fonts/IBM-Plex.zip"));
    for (;;) {
        QString error;
        const auto bytes = downloadResource(network, url, maxArchive, title,
            QCoreApplication::translate("Darkeye", "正在下载 IBM Plex 字体…"), parent, error);
        if (bytes) {
            if (installPlexFonts(*bytes, directory)) return true;
            error = QCoreApplication::translate("Darkeye", "字体包无效或无法安装到 %1。").arg(directory);
        }
        if (error.isEmpty() || QMessageBox::warning(parent, title, error,
                QMessageBox::Retry | QMessageBox::Cancel, QMessageBox::Retry) != QMessageBox::Retry)
            return false;
    }
}

} // namespace darkeye
