#pragma once

#include "domain/Work.h"

#include <QSet>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <optional>

namespace darkeye
{

struct WorkCrawlSnapshot final
{
    QString serial;
    QVariantMap values;
};

class WorkRepository final
{
public:
    explicit WorkRepository(QSqlDatabase database);

    [[nodiscard]] std::optional<Work> findById(qint64 workId,
                                               QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<WorkDetails> findDetailsById(qint64 workId,
                                                             QString *errorMessage = nullptr,
                                                             const QString &interfaceLocale = {}) const;
    [[nodiscard]] QList<qint64> allIds(bool includeDeleted = true,
                                       QString *errorMessage = nullptr) const;
    [[nodiscard]] QList<WorkSummary> search(const WorkSearch &search,
                                            QString *errorMessage = nullptr) const;
    [[nodiscard]] QSet<qint64> matchingWorkIds(
        const WorkSearch &search, QString *errorMessage = nullptr) const;
    [[nodiscard]] QList<qint64> matchingOriginalCoverWorkIds(
        const WorkSearch &search, const std::function<bool(const QString &, const QString &)> &matches,
        QString *errorMessage = nullptr) const;
    [[nodiscard]] QList<qint64> workIdsWithoutAlternateCoverBefore(
        const QString &releaseDate, QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<int> count(const WorkSearch &search,
                                           QString *errorMessage = nullptr) const;
    [[nodiscard]] bool existsSerial(const QString &serialNumber,
                                    QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<QSet<QString>> existingSerials(
        const QStringList &normalizedSerials, QString *errorMessage = nullptr) const;
    [[nodiscard]] QList<WorkCrawlSnapshot> loadCrawlSnapshots(QString *errorMessage = nullptr) const;
    [[nodiscard]] std::optional<qint64> findIdBySerial(
        const QString &serialNumber, QString *errorMessage = nullptr) const;
    [[nodiscard]] QStringList serialSuggestions() const;
    [[nodiscard]] QStringList actressSuggestions() const;
    [[nodiscard]] QStringList actorSuggestions() const;
    [[nodiscard]] QStringList directorSuggestions() const;
    [[nodiscard]] QStringList makerSuggestions() const;
    [[nodiscard]] QStringList labelSuggestions() const;
    [[nodiscard]] QStringList seriesSuggestions() const;
    [[nodiscard]] QList<NamedIdOption> makerOptions() const;
    [[nodiscard]] QList<NamedIdOption> labelOptions() const;
    [[nodiscard]] QList<NamedIdOption> seriesOptions() const;
    [[nodiscard]] QList<TagOption> tagOptions() const;
    [[nodiscard]] QList<WorkStateRecord> listByDeletedState(bool deleted,
                                                            const QString &keyword = {},
                                                            QString *errorMessage = nullptr) const;

    std::optional<qint64> insertSerial(const QString &serialNumber,
                                       QString *errorMessage = nullptr);
    std::optional<qint64> insertComplete(const Work &work, const QList<qint64> &actressIds,
                                         const QList<qint64> &actorIds, const QList<qint64> &tagIds,
                                         QString *errorMessage = nullptr, const QStringList &coverSourceUrls = {});
    bool setDeleted(qint64 workId, bool deleted, QString *errorMessage = nullptr);
    bool setDeletedMany(const QList<qint64> &workIds, bool deleted,
                        QString *errorMessage = nullptr);
    bool permanentlyRemoveDeletedMany(const QList<qint64> &workIds,
                                      QStringList *removedImageUrls = nullptr,
                                      QString *errorMessage = nullptr,
                                      QStringList *removedFanartFiles = nullptr);
    bool updateCrawledCover(qint64 workId, const QString &serial, const QString &filename,
                           QString *errorMessage = nullptr);
    bool updateCustomCover(const Work &expected, const QString &path,
                           QString *errorMessage = nullptr);
    [[nodiscard]] std::optional<bool> referencesImageFile(const QString &target, const QString &coverDirectory,
                                            const QString &fanartDirectory, qint64 excludeAlternateId,
                                            QString *errorMessage, qint64 excludeOriginalId = 0) const;
    [[nodiscard]] QStringList unreferencedFanartFiles(const QStringList &files,
                                                       QString *errorMessage = nullptr) const;
    bool updateFanartImage(qint64 workId, const QString &expectedSerial, qint64 fanartId,
                           const QString &expectedUrl, const QString &expectedFile,
                           const QString &url, const QString &file, QString *errorMessage = nullptr);
    bool supplementDetails(const Work &work, const QList<qint64> &actressIds,
                           const QList<qint64> &actorIds, const QList<qint64> &tagIds,
                           bool updateFanart, QString *errorMessage = nullptr);
    bool updateDetails(const Work &work, QString *errorMessage = nullptr,
                       bool preserveFanart = false);
    bool appendCoverSources(qint64 workId, const QString &expectedSerial, const QStringList &urls,
                            QString *errorMessage = nullptr, const QString &priorityUrl = {});
    struct Update {
        Work work;
        QList<qint64> actressIds, actorIds, tagIds;
        QString expectedSerial, privateDatabasePath;

        // Missing means keep. An engaged empty value clears the resource.
        std::optional<QString> originalCover, fanart;
        std::optional<QString> expectedOriginalCover, expectedFanart;
        // Alternate cover writes always require a compare-and-set.
        struct AlternateCover { QString expected, replacement; };
        std::optional<AlternateCover> alternateCover;
        std::optional<QStringList> coverSourceUrls;
        QStringList additionalCoverSourceUrls;
        QString priorityCoverSourceUrl;
        // Editor snapshot for merging concurrent metadata changes.
        std::optional<Work> original;
        std::optional<WorkRelations> originalRelations;
        std::optional<QStringList> expectedCoverSourceUrls;
    };
    bool updateComplete(const Update &request, QString *errorMessage = nullptr);

private:
    bool updateWorkFields(const Work &work, QString *errorMessage);

    QSqlDatabase m_database;
};

} // namespace darkeye
