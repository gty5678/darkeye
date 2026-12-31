#include "services/media/SpineThumbnail.h"
#include "services/capture/CrawlerPersistenceService.h"

#include "database/SqliteConnection.h"
#include "database/Transaction.h"
#include "database/repositories/CrawlTaskRepository.h"
#include <QSqlQuery>
#include <QSqlError>
#include "database/ResourceJournal.h"
#include "../media/ManagedImages_p.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include "domain/SerialNumber.h"
#include "services/media/ImageFetchService.h"
#include "services/external/LlmTranslationService.h"
#include "settings/Paths.h"
#include "utils/TextUtils.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <array>
#include <utility>

namespace darkeye
{

namespace
{

bool wants(const QSet<QString> &fields, const QString &field)
{
    return fields.isEmpty() || fields.contains(field);
}

QStringList strings(const QJsonObject &payload, const QString &key)
{
    QStringList result;
    for (const QJsonValue &value : payload.value(key).toArray())
    {
        const QString text = value.toString().trimmed();
        if (!text.isEmpty() && !result.contains(text))
            result.append(text);
    }
    return result;
}

std::optional<qint64> ensureReference(ReferenceRepository &repository, ReferenceKind kind,
                                      const QString &name, QString *errorMessage)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || (errorMessage != nullptr && !errorMessage->isEmpty()))
        return std::nullopt;
    std::optional<qint64> id = repository.findByName(kind, trimmed, errorMessage);
    if (!id.has_value() && (errorMessage == nullptr || errorMessage->isEmpty()))
        id = repository.create(
            {.kind = kind, .chineseName = trimmed, .japaneseName = trimmed}, errorMessage);
    return id;
}

QList<qint64> ensurePeople(PersonRepository &repository, PersonKind kind,
                           const QStringList &names, QString *errorMessage,
                           QList<qint64> *createdIds = nullptr)
{
    QList<qint64> ids;
    for (const QString &name : names)
    {
        std::optional<qint64> id = repository.findByName(kind, name, errorMessage,
                                                              PersonRepository::NameMatch::Unique);
        const bool missing = !id.has_value();
        if (missing && (errorMessage == nullptr || errorMessage->isEmpty()))
            id = repository.create(kind, {}, name, errorMessage);
        if (!id.has_value())
            return {};
        if (missing && createdIds != nullptr)
            createdIds->append(*id);
        if (!ids.contains(*id))
            ids.append(*id);
    }
    return ids;
}

QString mergeFanartUrls(const QString &existing, const QStringList &urls)
{
    if (urls.isEmpty())
        return existing;
    const QJsonDocument document = QJsonDocument::fromJson(existing.toUtf8());
    if (!existing.trimmed().isEmpty() && !document.isArray())
        return existing;

    QJsonArray entries = document.array();
    QSet<QString> seen;
    for (const QJsonValue &entry : entries)
        seen.insert(entry.toObject().value(QStringLiteral("url")).toString().trimmed());
    const qsizetype originalSize = entries.size();
    for (const QString &url : urls)
    {
        if (!seen.contains(url))
            entries.append(QJsonObject{{QStringLiteral("url"), url}, {QStringLiteral("file"), {}}});
    }
    return entries.size() == originalSize ? existing
        : QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact));
}

QMap<QString, bool> completeness(const WorkDetails &details)
{
    const Work &work = details.work;
    return {
        {QStringLiteral("cover"), !work.imageUrl.trimmed().isEmpty()},
        {QStringLiteral("actress"), !details.actresses.isEmpty()},
        {QStringLiteral("actor"), !details.actors.isEmpty()},
        {QStringLiteral("director"), !work.director.trimmed().isEmpty()},
        {QStringLiteral("release_date"), !work.releaseDate.trimmed().isEmpty()},
        {QStringLiteral("runtime"), work.runtime.value_or(0) > 0},
        {QStringLiteral("tag"), !details.tags.isEmpty()},
        {QStringLiteral("cn_title"), !work.chineseTitle.trimmed().isEmpty()},
        {QStringLiteral("jp_title"), !work.japaneseTitle.trimmed().isEmpty()},
        {QStringLiteral("cn_story"), !work.chineseStory.trimmed().isEmpty()},
        {QStringLiteral("jp_story"), !work.japaneseStory.trimmed().isEmpty()},
        {QStringLiteral("maker"), work.makerId.has_value()},
        {QStringLiteral("label"), work.labelId.has_value()},
        {QStringLiteral("series"), work.seriesId.has_value()},
        {QStringLiteral("fanart"), !work.fanartJson.trimmed().isEmpty()},
    };
}

} // namespace

CrawlerPersistenceService::CrawlerPersistenceService(QString databasePath, QString coverDirectory,
                                                     QUrl imageFetchEndpoint,
                                                     QObject *parent)
    : CrawlerPersistenceService(std::move(databasePath), std::move(coverDirectory),
                                std::move(imageFetchEndpoint),
                                [] { return settings::translation(); }, parent)
{
}

CrawlerPersistenceService::CrawlerPersistenceService(QString databasePath, QString coverDirectory,
                                                     QUrl imageFetchEndpoint,
                                                     TranslationSettings translationSettings,
                                                     QObject *parent)
    : CrawlerPersistenceService(std::move(databasePath), std::move(coverDirectory),
                                std::move(imageFetchEndpoint),
                                [settings = std::move(translationSettings)] { return settings; }, parent)
{
}

CrawlerPersistenceService::CrawlerPersistenceService(QString databasePath, QString coverDirectory,
                                                     QUrl imageFetchEndpoint,
                                                     SettingsProvider settingsProvider,
                                                     QObject *parent)
    : QObject(parent), m_databasePath(std::move(databasePath)),
      m_coverDirectory(std::move(coverDirectory)),
      m_imageFetch(new ImageFetchService(std::move(imageFetchEndpoint), this)),
      m_translation(new LlmTranslationService(std::move(settingsProvider), this))
{
    connect(this, &CrawlerPersistenceService::finished, this, [this] { m_taskId.clear(); });
    connect(m_translation, &LlmTranslationService::translationFinished, this,
            [this](quint64, const QString &translation, const QString &)
            {
                static constexpr std::array<std::pair<const char *, const char *>, 2> fields{{
                    {"jp_title", "cn_title"}, {"jp_story", "cn_story"}}};
                const auto [source, target] = fields.at(m_translationField);
                if (!translation.isEmpty())
                    m_pendingPayload.insert(QString::fromLatin1(target), translation);
                ++m_translationField;
                translateNextField();
            });
    connect(m_imageFetch, &ImageFetchService::requestFinished, this,
            [this](quint64, bool succeeded, const QString &destination, const QString &errorMessage)
            {
                if (m_activeSerial.isEmpty())
                    return;
                if (succeeded)
                {
                    const QString serial = m_activeSerial;
                    const qint64 workId = m_activeWorkId;
                    SqliteConnection connection;
                    QString updateError;
                    // Keep the unique download staged until the current owner is verified.
                    const QDir covers(m_coverDirectory);
                    if (!isManagedImagePath(m_coverDirectory, destination)) {
                        m_activeSerial.clear();
                        m_busy = false;
                        emit finished(serial, false, tr("无效的封面路径：%1").arg(destination));
                        return;
                    }
                    const auto digest = media::imageDigest(destination);
                    const QString preferred = covers.filePath(serial.toUpper() + QStringLiteral(".jpg"));
                    QString saved = destination;
                    if (QFileInfo(preferred).absolutePath() == covers.absolutePath()
                        && !QFileInfo::exists(preferred) && !QFileInfo(preferred).isSymLink()
                        && QFile::rename(destination, preferred))
                        saved = preferred;
                    media::recordCreation(saved, digest);
                    bool updated = connection.open(m_databasePath, false, &updateError);
                    if (updated)
                    {
                        WorkRepository works(connection.database());
                        Transaction tx(connection.database(), Transaction::Mode::Immediate);
                        updated = tx.isActive(&updateError);
                        if (updated && !m_taskId.isEmpty()) {
                            // Same transaction as the cover assignment. A human edit wins the race.
                            QSqlQuery mark(connection.database());
                            mark.prepare("UPDATE crawl_receipt SET cover_pending=0 WHERE task_id=? AND work_id=? "
                                         "AND cover_pending=1 AND original_cover=(SELECT coalesce(image_url,'') "
                                         "FROM work WHERE work_id=? AND serial_number=? AND coalesce(is_deleted,0)=0)");
                            mark.addBindValue(m_taskId);
                            mark.addBindValue(workId);
                            mark.addBindValue(workId);
                            mark.addBindValue(serial);
                            updated = mark.exec() && mark.numRowsAffected() == 1;
                            if (!updated) {
                                updateError = mark.lastError().isValid() ? mark.lastError().text()
                                    : tr("作品或封面已更改，请人工核对");
                                tx.rollback();
                                emit needsReview(serial, updateError);
                            }
                        }
                        const auto current = updated ? works.findById(workId, &updateError) : std::nullopt;
                        const bool replace = current && saved == destination
                            && current->imageUrl == QFileInfo(preferred).fileName()
                            && QFileInfo(preferred).absolutePath() == covers.absolutePath();
                        const QString filename = QFileInfo(replace ? preferred : saved).fileName();
                        updated = updated && current && works.updateCrawledCover(workId, serial, filename, &updateError);
                        if (updated && replace) {
                            updated = media::replaceOriginalCover(connection.database(), tx, workId,
                                                                  m_coverDirectory, filename, destination, &updateError);
                            if (updated) {
                                if (!QFile::remove(destination))
                                    updateError = tr("无法清理临时封面：%1").arg(destination);
                                media::forgetImage(destination);
                                saved = preferred;
                            }
                        } else if (updated) {
                            updated = tx.commit(&updateError);
                        }
                        if (!updated) tx.rollback();
                        if (updated)
                        {
                            const auto details = works.findDetailsById(workId, &updateError);
                            if (details.has_value())
                                emit completenessChanged(serial, completeness(*details));
                        }
                    }
                    m_activeSerial.clear();
                    m_busy = false;
                    if (updated) {
                        prepareSpineThumbnail(saved);
                        emit worksChanged();
                    } else if (connection.isOpen()) {
                        QStringList warnings;
                        media::cleanImage(connection.database(), QFileInfo(saved).fileName(), m_coverDirectory,
                                          {}, media::ImageRoot::Cover, warnings);
                        for (const auto &warning : warnings) updateError += u'；' + warning;
                    } else {
                        updateError += tr("；无法检查引用，保留新封面：%1").arg(saved);
                    }
                    emit finished(serial, updated, updateError);
                    return;
                }
                const QString serial = m_activeSerial;
                m_activeSerial.clear();
                m_busy = false;
                emit finished(serial, false, errorMessage);
            });
}

void CrawlerPersistenceService::persist(const QString &serialNumber, const QJsonObject &payload,
                                        const QSet<QString> &selectedFields)
{
    const QString serial = serialNumber.trimmed();
    if (serial.isEmpty() || m_busy)
        return;
    m_busy = true;
    m_pendingSerial = serial;
    m_pendingPayload = payload;
    m_pendingFields = selectedFields;
    m_translationField = 0;
    translateNextField();
}

void CrawlerPersistenceService::translateNextField()
{
    if (!settings::allowsSimplifiedChineseCrawlFields())
    {
        persistTranslatedPayload();
        return;
    }

    static constexpr std::array<std::pair<const char *, const char *>, 2> fields{{
        {"jp_title", "cn_title"}, {"jp_story", "cn_story"}}};
    while (m_translationField < static_cast<int>(fields.size()))
    {
        const auto [source, target] = fields.at(m_translationField);
        if (wants(m_pendingFields, QString::fromLatin1(target)))
        {
            const QString text = m_pendingPayload.value(QString::fromLatin1(source)).toString().trimmed();
            if (!text.isEmpty())
            {
                static_cast<void>(m_translation->translate(text));
                return;
            }
        }
        ++m_translationField;
    }
    persistTranslatedPayload();
}

void CrawlerPersistenceService::persistTranslatedPayload()
{
    const QString serial = m_pendingSerial;
    const QJsonObject payload = m_pendingPayload;
    const QSet<QString> selectedFields = m_pendingFields;
    QString errorMessage;
    qint64 workId = 0;
    QList<qint64> createdActressIds;
    if (!persistDatabase(serial, payload, selectedFields, workId, errorMessage,
                         createdActressIds))
    {
        m_busy = false;
        emit finished(serial, false, errorMessage);
        return;
    }
    emit workPersisted(workId, serial);
    emit worksChanged();
    emit actressesChanged();
    emit actorsChanged();
    if (!createdActressIds.isEmpty())
        emit actressesCreated(createdActressIds);
    {
        SqliteConnection connection;
        QString completenessError;
        if (connection.open(m_databasePath, true, &completenessError))
        {
            WorkRepository works(connection.database());
            const auto details = works.findDetailsById(workId, &completenessError);
            if (details.has_value())
                emit completenessChanged(serial, completeness(*details));
        }
    }
    if (!wants(selectedFields, QStringLiteral("cover")))
    {
        m_busy = false;
        emit finished(serial, true, {});
        return;
    }
    QStringList coverUrls = strings(payload, QStringLiteral("cover_url_list"));
    if (coverUrls.isEmpty())
    {
        m_busy = false;
        emit finished(serial, true, {});
        return;
    }
    downloadCover(serial, workId, std::move(coverUrls));
}

void CrawlerPersistenceService::persistQueued(const CrawlTask &task)
{
    const QString serial = task.serialNumber;
    if (m_busy) return;
    m_taskId = task.taskId;
    const auto review = [this, serial](const QString &reason) {
        emit needsReview(serial, reason);
        emit finished(serial, false, reason);
    };
    if (task.interrupted || task.coverOnly || task.retryCount > 0) {
        SqliteConnection db;
        QString error;
        if (!db.open(m_databasePath, true, &error)) {
            review(error);
            return;
        }
        {
            QSqlQuery query(db.database());
            query.prepare("SELECT r.cover_pending,w.serial_number,coalesce(w.image_url,''),r.original_cover "
                          "FROM crawl_receipt r LEFT JOIN work w ON r.work_id=w.work_id "
                          "AND coalesce(w.is_deleted,0)=0 WHERE r.task_id=?");
            query.addBindValue(task.taskId);
            if (!query.exec()) {
                review(query.lastError().text());
                return;
            }
            if (query.next()) {
                if (query.value(1).toString() != serial) {
                    review(tr("入库记录与当前作品不匹配"));
                    return;
                }
                if (!query.value(0).toBool()) {
                    emit finished(serial, true, {});
                    return;
                }
                if (query.value(2).toString() != query.value(3).toString()) {
                    review(tr("封面已被修改，请人工核对"));
                    return;
                }
                query.finish();
                persistCover(serial, task.payload);
                return;
            }
        }
        if (task.interrupted || task.coverOnly) {
            review(tr("缺少入库凭据，无法确认上次写入结果"));
            return;
        }
    }
    persist(serial, task.payload, task.selectedFields);
}

void CrawlerPersistenceService::persistCover(const QString &serial, const QJsonObject &payload)
{
    if (m_busy)
        return;
    QString error;
    SqliteConnection connection;
    std::optional<qint64> workId;
    if (connection.open(m_databasePath, true, &error))
        workId = WorkRepository(connection.database()).findIdBySerial(serial, &error);
    if (!workId)
    {
        emit finished(serial, false, error.isEmpty() ? QStringLiteral("找不到待修复封面的作品") : error);
        return;
    }
    QStringList urls = strings(payload, QStringLiteral("cover_url_list"));
    if (urls.isEmpty())
    {
        emit finished(serial, false, QStringLiteral("缺少待修复的封面地址"));
        return;
    }
    m_busy = true;
    downloadCover(serial, *workId, std::move(urls));
}

void CrawlerPersistenceService::downloadCover(const QString &serial, qint64 workId, QStringList urls)
{
    m_activeSerial = serial;
    m_activeWorkId = workId;
    auto selection = ImageFetchService::CoverSelection::FirstAvailable;
    {
        SqliteConnection connection;
        if (connection.open(m_databasePath, true))
            selection = ImageFetchService::coverSelection(connection.database(), serial);
    }
    // Report the attempt even when local validation rejects the destination.
    emit coverDownloadStarted(serial, urls.size());
    const QString destination = QDir(m_coverDirectory).filePath(
        QStringLiteral("cover-%1.jpg").arg(QUuid::createUuid().toString(QUuid::Id128)));
    if (!isManagedImagePath(m_coverDirectory, destination)) {
        m_activeSerial.clear();
        m_busy = false;
        emit finished(serial, false, tr("无效的封面路径：%1").arg(destination));
        return;
    }
    [[maybe_unused]] const auto requestId =
        m_imageFetch->fetchCoverToJpeg(std::move(urls), destination, selection);
}

namespace
{

struct CrawledTagNames
{
    QStringList genres;
    QStringList mappedNames;
    bool hasSuppliedGenres = false;
};

CrawledTagNames prepareCrawledTagNames(const QJsonObject &payload)
{
    const QDir configDirectory(settings::Paths().configDirectory());
    const QSet<QString> excludedGenres = utils::loadExcludedGenres(
        configDirectory.filePath(QStringLiteral("exclude_genre.json")));
    CrawledTagNames names;
    names.genres = strings(payload, QStringLiteral("tag_list"));
    names.hasSuppliedGenres = !names.genres.isEmpty();
    names.genres.removeIf([&](const QString &name) { return excludedGenres.contains(name); });
    names.mappedNames = utils::tagNamesFromText(
        payload.value(QStringLiteral("jp_title")).toString(),
        configDirectory.filePath(QStringLiteral("tag_map.json")));
    return names;
}

QList<qint64> resolveTagNames(ReferenceRepository &references, const CrawledTagNames &names,
                             QString &errorMessage, bool *createdTags = nullptr)
{
    if (createdTags)
        *createdTags = false;
    const QList<TagRecord> records = references.listTags(&errorMessage);
    if (!errorMessage.isEmpty())
        return {};
    const auto findTag = [&records](const QString &name) -> std::optional<qint64>
    {
        const auto found = std::find_if(records.cbegin(), records.cend(), [&name](const TagRecord &tag)
        { return tag.name == name || tag.aliases.contains(name); });
        return found == records.cend() ? std::nullopt : std::optional{found->id};
    };

    QList<qint64> ids;
    for (const QString &name : names.genres)
    {
        auto id = findTag(name);
        if (!id)
        {
            id = references.createTag({.name = name}, &errorMessage);
            if (!id)
                return ids;
            if (createdTags)
                *createdTags = true;
        }
        if (!ids.contains(*id))
            ids.append(*id);
    }

    // Title mappings can only select tags already present before this crawl.
    for (const QString &name : names.mappedNames)
    {
        const auto id = findTag(name);
        if (id && !ids.contains(*id))
            ids.append(*id);
    }
    return ids;
}

} // namespace

QList<qint64> CrawlerPersistenceService::resolveCrawledTags(
    ReferenceRepository &references, const QJsonObject &payload, QString &errorMessage,
    bool *createdTags)
{
    return resolveTagNames(references, prepareCrawledTagNames(payload), errorMessage, createdTags);
}

bool CrawlerPersistenceService::persistDatabase(const QString &serialNumber,
                                                const QJsonObject &payload,
                                                const QSet<QString> &selectedFields,
                                                qint64 &workId, QString &errorMessage,
                                                QList<qint64> &createdActressIds)
{
    const auto text = [&payload](const QString &key) { return payload.value(key).toString(); };
    const auto personNames = [&](const QString &field, const QString &key) {
        return wants(selectedFields, field)
            ? utils::cleanCrawledPersonNames(payload.value(key).toArray()) : QStringList{};
    };
    const QStringList actresses = personNames(QStringLiteral("actress"), QStringLiteral("actress_list"));
    const QStringList actors = personNames(QStringLiteral("actor"), QStringLiteral("actor_list"));
    const bool updateTags = wants(selectedFields, QStringLiteral("tag"));
    const CrawledTagNames tagNames = updateTags ? prepareCrawledTagNames(payload) : CrawledTagNames{};
    const QStringList coverSourceUrls = wants(selectedFields, QStringLiteral("cover"))
        ? strings(payload, QStringLiteral("cover_url_list")) : QStringList{};
    const QString priorityCoverUrl = serial::fanzaPlCoverUrl(text(QStringLiteral("fanza_video_id")));
    const QStringList fanartUrls = wants(selectedFields, QStringLiteral("fanart"))
        ? strings(payload, QStringLiteral("fanart_url_list")) : QStringList{};
    const bool includeChineseText = settings::allowsSimplifiedChineseCrawlFields();

    SqliteConnection connection;
    if (!connection.open(m_databasePath, false, &errorMessage))
        return false;
    // Reserve the writer before resolving IDs so a concurrent crawl sees the committed rows.
    Transaction transaction(connection.database(), Transaction::Mode::Immediate);
    if (!transaction.isActive(&errorMessage))
        return false;
    WorkRepository works(connection.database());
    PersonRepository people(connection.database());
    ReferenceRepository references(connection.database());
    const auto existingId = works.findIdBySerial(serialNumber, &errorMessage);
    if (!errorMessage.isEmpty())
        return false;

    Work value;
    QStringList previousCovers;
    QList<qint64> actressIds;
    QList<qint64> actorIds;
    QList<qint64> tagIds;
    if (existingId.has_value())
    {
        const auto details = works.findDetailsById(*existingId, &errorMessage);
        if (!details.has_value())
            return false;
        value = details->work;
        previousCovers = details->coverSourceUrls;
        for (const WorkPersonReference &person : details->actresses) actressIds.append(person.id);
        for (const WorkPersonReference &person : details->actors) actorIds.append(person.id);
        for (const TagOption &tag : details->tags) tagIds.append(tag.id);
    }
    const Work previous = value;
    const auto previousActresses = actressIds;
    const auto previousActors = actorIds;
    const auto previousTags = tagIds;
    value.serialNumber = serialNumber;
    if (wants(selectedFields, QStringLiteral("hidden_info")))
    {
        const auto applyPlatformId = [&text](QString &field, const QString &key) {
            const QString id = text(key).trimmed();
            if (!id.isEmpty())
                field = id;
        };
        applyPlatformId(value.fanzaVideoId, QStringLiteral("fanza_video_id"));
        applyPlatformId(value.fanzaDvdId, QStringLiteral("fanza_dvd_id"));
        applyPlatformId(value.dugaId, QStringLiteral("duga_id"));
        applyPlatformId(value.mgsId, QStringLiteral("mgs_id"));
    }
    const auto applyText = [&](QString &target, const QString &field) {
        const QString incoming = text(field);
        if (wants(selectedFields, field) && !incoming.trimmed().isEmpty())
            target = incoming;
    };
    applyText(value.director, QStringLiteral("director"));
    const QString releaseDate = text(QStringLiteral("release_date")).trimmed();
    const QDate date = QDate::fromString(releaseDate, Qt::ISODate);
    if (wants(selectedFields, QStringLiteral("release_date")) && date.isValid()
        && date.toString(Qt::ISODate) == releaseDate)
        value.releaseDate = releaseDate;
    const int runtime = payload.value(QStringLiteral("runtime")).toInt();
    if (wants(selectedFields, QStringLiteral("runtime")) && runtime > 0)
        value.runtime = runtime;
    if (includeChineseText)
    {
        applyText(value.chineseTitle, QStringLiteral("cn_title"));
        applyText(value.chineseStory, QStringLiteral("cn_story"));
    }
    applyText(value.japaneseTitle, QStringLiteral("jp_title"));
    applyText(value.japaneseStory, QStringLiteral("jp_story"));
    const QString oldFanart = value.fanartJson;
    value.fanartJson = mergeFanartUrls(oldFanart, fanartUrls);
    const auto applyReference = [&](std::optional<qint64> &target, ReferenceKind kind,
                                    const QString &field) {
        const QString name = text(field).trimmed();
        if (!wants(selectedFields, field) || name.isEmpty())
            return true;
        target = ensureReference(references, kind, name, &errorMessage);
        return target.has_value();
    };
    if (!applyReference(value.makerId, ReferenceKind::Maker, QStringLiteral("maker"))
        || !applyReference(value.labelId, ReferenceKind::Label, QStringLiteral("label"))
        || !applyReference(value.seriesId, ReferenceKind::Series, QStringLiteral("series")))
        return false;

    QList<qint64> newActressIds;
    if (!actresses.isEmpty())
    {
        actressIds = ensurePeople(people, PersonKind::Actress, actresses, &errorMessage, &newActressIds);
        if (actressIds.isEmpty())
            return false;
    }
    if (!actors.isEmpty())
    {
        actorIds = ensurePeople(people, PersonKind::Actor, actors, &errorMessage);
        if (actorIds.isEmpty())
            return false;
    }
    if (updateTags)
    {
        const auto crawledTags = resolveTagNames(references, tagNames, errorMessage);
        if (!errorMessage.isEmpty())
            return false;
        if (!crawledTags.isEmpty() && tagNames.hasSuppliedGenres)
            tagIds = crawledTags;
        else
            for (const qint64 id : crawledTags)
                if (!tagIds.contains(id))
                    tagIds.append(id);
    }
    qint64 persistedId;
    if (existingId.has_value())
    {
        const bool fanartChanged = value.fanartJson != oldFanart;
        const bool coversChanged = std::any_of(coverSourceUrls.cbegin(), coverSourceUrls.cend(),
            [&](const QString &url) { return !previousCovers.contains(url); })
            || (!priorityCoverUrl.isEmpty() && coverSourceUrls.contains(priorityCoverUrl)
                && previousCovers.value(0) != priorityCoverUrl);
        const bool unchanged = !value.deleted && previous == value && previousActresses == actressIds
            && previousActors == actorIds && previousTags == tagIds && !coversChanged;
        if (!unchanged) {
            WorkRepository::Update update{.work = value, .actressIds = actressIds, .actorIds = actorIds, .tagIds = tagIds};
            update.originalCover = value.imageUrl;
            if (fanartChanged) {
                update.fanart = value.fanartJson;
                update.expectedFanart = oldFanart;
            }
            update.additionalCoverSourceUrls = coverSourceUrls;
            update.priorityCoverSourceUrl = priorityCoverUrl;
            if (!works.updateComplete(update, &errorMessage)) return false;
        }
        persistedId = *existingId;
    }
    else
    {
        const auto created = works.insertComplete(value, actressIds, actorIds, tagIds, &errorMessage,
                                                  coverSourceUrls);
        if (!created.has_value())
            return false;
        persistedId = *created;
    }
    if (!m_taskId.isEmpty()) {
        // Commit the work and its receipt together, before touching the private queue.
        QSqlQuery receipt(connection.database());
        receipt.prepare("INSERT INTO crawl_receipt(task_id,work_id,original_cover,cover_pending) SELECT ?,work_id,coalesce(image_url,''),? "
                        "FROM work WHERE work_id=?");
        receipt.addBindValue(m_taskId);
        receipt.addBindValue(!coverSourceUrls.isEmpty());
        receipt.addBindValue(persistedId);
        if (!receipt.exec() || receipt.numRowsAffected() != 1) {
            errorMessage = receipt.lastError().text();
            return false;
        }
    }
    if (!transaction.commit(&errorMessage))
        return false;
    workId = persistedId;
    createdActressIds = std::move(newActressIds);
    return true;
}

} // namespace darkeye
