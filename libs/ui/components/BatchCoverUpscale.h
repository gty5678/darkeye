#pragma once

#include "database/repositories/WorkRepository.h"

#include <QDate>
#include <QElapsedTimer>
#include <QObject>

namespace darkeye {

namespace cover_maker { class UpscaleClient; }

class BatchCoverUpscale final : public QObject
{
    Q_OBJECT

public:
    BatchCoverUpscale(QSqlDatabase database, QString coverDirectory, QDate cutoff,
                      QList<qint64> workIds, QObject *parent);

    void start();

signals:
    void coverSaved(qint64 workId);
    void finished(qsizetype saved, qsizetype skipped, qsizetype failed);

private:
    void processNext();
    void finishRequest();
    void recordFailure(const QString &serial, const QString &error);

    WorkRepository m_repository;
    QString m_databasePath;
    QString m_coverDirectory;
    QDate m_cutoff;
    QList<qint64> m_workIds;
    cover_maker::UpscaleClient *m_client;
    std::optional<Work> m_current;
    QElapsedTimer m_requestStarted;
    qsizetype m_next = 0;
    qsizetype m_saved = 0;
    qsizetype m_skipped = 0;
    qsizetype m_failed = 0;
};

} // namespace darkeye
