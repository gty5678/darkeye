#pragma once

#include <functional>
#include <QList>
#include <QPair>
#include <QSqlDatabase>
#include <QStringList>

namespace darkeye {

struct VideoScanCallbacks
{
    std::function<bool()> cancelled;
    std::function<void()> onVideo;
    std::function<void()> onMatching;
    bool stopped() const { return cancelled && cancelled(); }
};

struct VideoLibraryScanResult
{
    bool succeeded = false;
    int scannedFiles = 0;
    int unmatchedSerials = 0;
    int updatedWorks = 0;
    QStringList missingSerials;
    QList<QPair<QString, QString>> filesWithoutSerial;
    QString errorMessage;
};

class VideoLibraryService final
{
public:
    explicit VideoLibraryService(QSqlDatabase database);

    [[nodiscard]] VideoLibraryScanResult scanMissingSerials(
        const QStringList &folders, const VideoScanCallbacks &callbacks = {});
    [[nodiscard]] VideoLibraryScanResult synchronizeVideoUrls(
        const QStringList &folders, const VideoScanCallbacks &callbacks = {});

private:
    QSqlDatabase m_database;
};

} // namespace darkeye
