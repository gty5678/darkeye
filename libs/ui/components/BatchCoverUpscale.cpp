#include "ui/components/BatchCoverUpscale.h"

#include "cover_maker/UpscaleClient.h"
#include "services/media/WorkCoverStorage.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QDebug>
#include <QImageReader>
#include <QTimer>
#include <algorithm>
#include <utility>

namespace darkeye {

BatchCoverUpscale::BatchCoverUpscale(QSqlDatabase database, QString coverDirectory,
                                    QDate cutoff, QList<qint64> workIds, QObject *parent)
    : QObject(parent), m_repository(database), m_databasePath(database.databaseName()),
      m_coverDirectory(std::move(coverDirectory)), m_cutoff(cutoff),
      m_workIds(std::move(workIds)), m_client(new cover_maker::UpscaleClient(this))
{
    connect(m_client, &cover_maker::UpscaleClient::busyChanged, this, [this](bool busy) {
        if (busy)
            m_requestStarted.start();
    });
    connect(m_client, &cover_maker::UpscaleClient::failed, this, [this](const QString &error) {
        recordFailure(m_current->serialNumber, error);
        finishRequest();
    });
    connect(m_client, &cover_maker::UpscaleClient::completed, this, [this](const QImage &image) {
        const QString path = alternateCoverPath(*m_current, QStringLiteral("jpg"));
        QString error;
        if (saveAlternateCover(m_databasePath, m_coverDirectory, *m_current, path, image, &error)) {
            ++m_saved;
            emit coverSaved(m_current->id);
        } else {
            recordFailure(m_current->serialNumber, error);
        }
        finishRequest();
    });
}

void BatchCoverUpscale::start()
{
    QTimer::singleShot(0, this, &BatchCoverUpscale::processNext);
}

void BatchCoverUpscale::processNext()
{
    while (m_next < m_workIds.size()) {
        const qint64 id = m_workIds.at(m_next++);
        QString error;
        auto work = m_repository.findById(id, &error);
        if (!error.isEmpty()) {
            recordFailure(QString::number(id), error);
            continue;
        }
        if (!work || work->deleted || !work->image2Url.trimmed().isEmpty()
            || work->imageUrl.trimmed().isEmpty()) {
            ++m_skipped;
            continue;
        }
        const auto released = QDate::fromString(work->releaseDate.trimmed().left(10), Qt::ISODate);
        if (!released.isValid() || released >= m_cutoff) {
            ++m_skipped;
            continue;
        }

        QImageReader reader(utils::preferredCoverPath(m_coverDirectory, work->imageUrl, {}));
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (size.width() > 4096 || size.height() > 4096) {
            recordFailure(work->serialNumber, QCoreApplication::translate(
                "Darkeye", "原封面超过 4096 像素，无法进行 2 倍超分"));
            continue;
        }
        const QImage image = reader.read();
        if (image.isNull()) {
            recordFailure(work->serialNumber, reader.errorString());
            continue;
        }

        m_current = std::move(work);
        m_requestStarted.start();
        m_client->startConfigured(image);
        return;
    }
    emit finished(m_saved, m_skipped, m_failed);
}

void BatchCoverUpscale::finishRequest()
{
    m_current.reset();
    if (m_next >= m_workIds.size()) {
        emit finished(m_saved, m_skipped, m_failed);
        return;
    }

    constexpr qint64 intervalMs = 60'000;
    // A slow request must finish before the next one starts.
    const auto delay = std::max<qint64>(0, intervalMs - m_requestStarted.elapsed());
    QTimer::singleShot(static_cast<int>(delay), Qt::PreciseTimer, this,
                       &BatchCoverUpscale::processNext);
}

void BatchCoverUpscale::recordFailure(const QString &serial, const QString &error)
{
    ++m_failed;
    qWarning().noquote() << "Batch cover upscale:" << serial << error;
}

} // namespace darkeye
