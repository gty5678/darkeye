#include "database/SchemaManager.h"

#include "database/SqlScriptRunner.h"
#include "database/repositories/CrawlTaskRepository.h"
#include "database/Transaction.h"
#include "settings/Paths.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QMap>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>

namespace darkeye {

namespace {

constexpr int kRequiredPublicDbVersion = 4;
constexpr int kRequiredPrivateDbVersion = 3;
constexpr char kWorkCoverSourceSchema[] = ":/sql/public/v2-v3/work-cover-source.sql";
constexpr char kWorkFanartSchema[] = ":/sql/public/v2-v3/work-fanart.sql";

const QStringList kPersonTables{QStringLiteral("actress"), QStringLiteral("actor")};
constexpr char kAvatarLockColumn[] = "avatar_locked INTEGER NOT NULL DEFAULT 0 CHECK (avatar_locked IN (0, 1))";

const QStringList &tagTypeLanguageColumns()
{
    static const QStringList columns{
        QStringLiteral("name_ja"), QStringLiteral("name_zh_tw"), QStringLiteral("name_ko")};
    return columns;
}

const QStringList &workV3Columns()
{
    static const QStringList columns{
        QStringLiteral("zh_tw_title"), QStringLiteral("zh_tw_story"),
        QStringLiteral("ko_title"), QStringLiteral("ko_story"),
        QStringLiteral("image2_url"),
        QStringLiteral("fanza_video_id"), QStringLiteral("fanza_dvd_id"),
        QStringLiteral("duga_id"), QStringLiteral("mgs_id"),
    };
    return columns;
}

QMap<QString, QStringList> requiredColumns(DatabaseKind kind)
{
    if (kind == DatabaseKind::Public) {
        return {
            {QStringLiteral("crawl_receipt"),
             {QStringLiteral("task_id"), QStringLiteral("work_id"), QStringLiteral("original_cover"),
              QStringLiteral("cover_pending")}},
            {QStringLiteral("work"),
             QStringList{QStringLiteral("work_id"), QStringLiteral("serial_number"),
              QStringLiteral("runtime"), QStringLiteral("notes"),
              QStringLiteral("maker_id"), QStringLiteral("label_id"),
              QStringLiteral("series_id"),
              QStringLiteral("is_deleted")} + workV3Columns()},
            {QStringLiteral("work_cover_source"),
             {QStringLiteral("work_id"), QStringLiteral("url"), QStringLiteral("position")}},
            {QStringLiteral("work_fanart"),
             {QStringLiteral("fanart_id"), QStringLiteral("work_id"), QStringLiteral("position"),
              QStringLiteral("url"), QStringLiteral("local_file")}},
            {QStringLiteral("actress"),
             {QStringLiteral("actress_id"), QStringLiteral("notes"),
              QStringLiteral("need_update"), QStringLiteral("birthplace"), QStringLiteral("avatar_locked")}},
            {QStringLiteral("actor"),
             {QStringLiteral("actor_id"), QStringLiteral("notes"), QStringLiteral("avatar_locked")}},
            {QStringLiteral("actress_name"), {QStringLiteral("zh_tw"), QStringLiteral("ko")}},
            {QStringLiteral("actor_name"), {QStringLiteral("zh_tw"), QStringLiteral("ko")}},
            {QStringLiteral("maker"),
             {QStringLiteral("maker_id"), QStringLiteral("jp_name")}},
            {QStringLiteral("label"),
             {QStringLiteral("label_id"), QStringLiteral("jp_name"), QStringLiteral("aliases")}},
            {QStringLiteral("series"),
             {QStringLiteral("series_id"), QStringLiteral("aliases")}},
            {QStringLiteral("tag"),
             {QStringLiteral("tag_id"), QStringLiteral("tag_name"),
              QStringLiteral("tag_type_id"), QStringLiteral("redirect_tag_id"),
              QStringLiteral("name_language")}},
            {QStringLiteral("tag_type"), tagTypeLanguageColumns()},
        };
    }
    return {
        {QStringLiteral("crawl_queue"),
         {QStringLiteral("task_id"), QStringLiteral("serial"), QStringLiteral("position"),
          QStringLiteral("descriptor"), QStringLiteral("status"), QStringLiteral("claimed"),
          QStringLiteral("updated")}},
        {QStringLiteral("favorite_actress"),
         {QStringLiteral("favorite_actress_id"), QStringLiteral("actress_id"),
          QStringLiteral("jp_name"), QStringLiteral("added_time")}},
        {QStringLiteral("favorite_work"),
         {QStringLiteral("favorite_work_id"), QStringLiteral("work_id"),
          QStringLiteral("serial_number"), QStringLiteral("added_time")}},
        {QStringLiteral("masturbation"),
         {QStringLiteral("masturbation_id"), QStringLiteral("work_id"),
          QStringLiteral("serial_number"), QStringLiteral("start_time"),
          QStringLiteral("rating")}},
        {QStringLiteral("love_making"),
         {QStringLiteral("love_making_id"), QStringLiteral("event_time"),
          QStringLiteral("rating")}},
        {QStringLiteral("sexual_arousal"),
         {QStringLiteral("sexual_arousal_id"), QStringLiteral("arousal_time")}},
    };
}

bool setError(QString *errorMessage, const QString &message)
{
    if (errorMessage != nullptr)
        *errorMessage = message;
    return false;
}

bool configArray(const QString &filePath, QJsonArray *entries, QString *errorMessage)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return setError(errorMessage, QStringLiteral("无法读取参考数据配置：%1").arg(filePath));
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray())
        return setError(errorMessage, QStringLiteral("参考数据配置 JSON 无效：%1").arg(filePath));
    *entries = document.array();
    return true;
}

bool textField(const QJsonObject &object, const QString &name, QString *value,
               QString *errorMessage)
{
    const QJsonValue jsonValue = object.value(name);
    if (jsonValue.isUndefined() || jsonValue.isNull()) {
        value->clear();
        return true;
    }
    if (!jsonValue.isString())
        return setError(errorMessage, QStringLiteral("参考数据配置 JSON 的 %1 必须是字符串或 null").arg(name));
    *value = jsonValue.toString();
    return true;
}

bool insertConfigReferences(QSqlDatabase database, const QString &table, const QJsonArray &entries,
                             const QString &extraField, bool makers, QString *errorMessage)
{
    for (const QJsonValue &value : entries) {
        if (!value.isObject())
            return setError(errorMessage, QStringLiteral("参考数据配置 JSON 必须是对象列表"));
        const QJsonObject object = value.toObject();
        QString cn, jp, aliases, detail, extra;
        if (!textField(object, QStringLiteral("cn_name"), &cn, errorMessage)
            || !textField(object, QStringLiteral("jp_name"), &jp, errorMessage)
            || !textField(object, QStringLiteral("aliases"), &aliases, errorMessage)
            || !textField(object, QStringLiteral("detail"), &detail, errorMessage)
            || (!extraField.isEmpty() && !textField(object, extraField, &extra, errorMessage)))
            return false;
        if (cn.trimmed().isEmpty() && jp.trimmed().isEmpty())
            return setError(errorMessage, QStringLiteral("参考数据配置 JSON 名称不能为空"));
        QStringList columns{QStringLiteral("cn_name"), QStringLiteral("jp_name"),
                            QStringLiteral("aliases"), QStringLiteral("detail")};
        if (!extraField.isEmpty()) columns.append(extraField);
        QStringList placeholders;
        placeholders.fill(QStringLiteral("?"), columns.size());
        QSqlQuery insert(database);
        insert.prepare(QStringLiteral("INSERT INTO %1(%2) VALUES(%3)")
                           .arg(table, columns.join(','), placeholders.join(',')));
        insert.addBindValue(cn); insert.addBindValue(jp); insert.addBindValue(aliases);
        insert.addBindValue(detail); if (!extraField.isEmpty()) insert.addBindValue(extra);
        if (!insert.exec()) return setError(errorMessage, insert.lastError().text());
        if (!makers) continue;
        // SQLite's last inserted row ID changes when prefix rows are inserted.
        const QVariant makerId = insert.lastInsertId();
        const QJsonValue prefixes = object.value(QStringLiteral("prefixes"));
        if (!prefixes.isUndefined() && !prefixes.isNull() && !prefixes.isArray())
            return setError(errorMessage, QStringLiteral("片商前缀配置必须是列表"));
        QSqlQuery insertPrefix(database);
        insertPrefix.prepare(QStringLiteral("INSERT INTO prefix_maker_relation(prefix, maker_id) VALUES(?, ?)"));
        QSet<QString> seen;
        for (const QJsonValue &prefixValue : prefixes.toArray()) {
            if (!prefixValue.isString())
                return setError(errorMessage, QStringLiteral("片商前缀配置必须是字符串"));
            const QString prefix = prefixValue.toString().trimmed();
            if (prefix.isEmpty() || seen.contains(prefix)) continue;
            seen.insert(prefix);
            insertPrefix.bindValue(0, prefix);
            insertPrefix.bindValue(1, makerId);
            if (!insertPrefix.exec()) return setError(errorMessage, insertPrefix.lastError().text());
        }
    }
    return true;
}

bool importConfigPublicReferences(QSqlDatabase database, QString *errorMessage)
{
    QJsonArray labels, makers, series;
    const QDir configDirectory(settings::Paths().configDirectory());
    if (!configArray(configDirectory.filePath(QStringLiteral("label.json")), &labels, errorMessage)
        || !configArray(configDirectory.filePath(QStringLiteral("maker_prefix.json")), &makers, errorMessage)
        || !configArray(configDirectory.filePath(QStringLiteral("series.json")), &series, errorMessage))
        return false;
    Transaction transaction(database);
    if (!transaction.isActive()) return setError(errorMessage, transaction.errorString());
    for (const QString &table : {QStringLiteral("prefix_maker_relation"), QStringLiteral("maker"),
                                 QStringLiteral("label"), QStringLiteral("series")}) {
        QSqlQuery clear(database);
        if (!clear.exec(QStringLiteral("DELETE FROM %1").arg(table)))
            return setError(errorMessage, clear.lastError().text());
    }
    if (!insertConfigReferences(database, QStringLiteral("label"), labels, {}, false, errorMessage)
        || !insertConfigReferences(database, QStringLiteral("maker"), makers,
                                    QStringLiteral("logo_url"), true, errorMessage)
        || !insertConfigReferences(database, QStringLiteral("series"), series,
                                    QStringLiteral("related_series"), false, errorMessage))
        return false;
    return transaction.commit() || setError(errorMessage, transaction.errorString());
}

} // namespace

QString SchemaManager::requiredVersion(DatabaseKind kind)
{
    return QString::number(kind == DatabaseKind::Public ? kRequiredPublicDbVersion
                                                        : kRequiredPrivateDbVersion);
}

QStringList SchemaManager::requiredTables(DatabaseKind kind)
{
    if (kind == DatabaseKind::Public) {
        return {
            QStringLiteral("crawl_receipt"),
            QStringLiteral("actor"),
            QStringLiteral("actor_name"),
            QStringLiteral("actress"),
            QStringLiteral("actress_name"),
            QStringLiteral("label"),
            QStringLiteral("maker"),
            QStringLiteral("prefix_maker_relation"),
            QStringLiteral("series"),
            QStringLiteral("tag"),
            QStringLiteral("tag_type"),
            QStringLiteral("work"),
            QStringLiteral("work_actor_relation"),
            QStringLiteral("work_actress_relation"),
            QStringLiteral("work_cover_source"),
            QStringLiteral("work_fanart"),
            QStringLiteral("work_tag_relation"),
        };
    }
    return {
        QStringLiteral("crawl_queue"),
        QStringLiteral("favorite_actress"),
        QStringLiteral("favorite_work"),
        QStringLiteral("love_making"),
        QStringLiteral("masturbation"),
        QStringLiteral("sexual_arousal"),
    };
}

bool SchemaManager::needsWorkV3Upgrade(const SqliteConnection &connection)
{
    const auto columns = connection.database().record(QStringLiteral("work"));
    const auto coverColumns = connection.database().record(QStringLiteral("work_cover_source"));
    return columns.contains(QStringLiteral("fcover_url"))
        || columns.contains(QStringLiteral("fanart"))
        || !connection.database().tables(QSql::Tables).contains(QStringLiteral("work_fanart"))
        || !coverColumns.contains(QStringLiteral("position")) || coverColumns.contains(QStringLiteral("source"))
        || std::any_of(workV3Columns().cbegin(), workV3Columns().cend(),
                       [&columns](const QString &column) { return !columns.contains(column); });
}

bool SchemaManager::needsTagLanguageUpgrade(const SqliteConnection &connection)
{
    return !connection.database().record(QStringLiteral("tag")).contains(QStringLiteral("name_language"));
}

bool SchemaManager::needsTagGroupRemoval(const SqliteConnection &connection)
{
    return connection.database().record(QStringLiteral("tag")).contains(QStringLiteral("group_id"));
}

bool SchemaManager::needsTagTypeLanguageUpgrade(const SqliteConnection &connection)
{
    const auto columns = connection.database().record(QStringLiteral("tag_type"));
    return std::any_of(tagTypeLanguageColumns().cbegin(), tagTypeLanguageColumns().cend(),
                       [&columns](const QString &column) { return !columns.contains(column); });
}

bool SchemaManager::needsActressBirthplaceUpgrade(const SqliteConnection &connection)
{
    return !connection.database().record(QStringLiteral("actress")).contains(QStringLiteral("birthplace"));
}

bool SchemaManager::needsPersonAvatarLockUpgrade(const SqliteConnection &connection)
{
    return std::any_of(kPersonTables.cbegin(), kPersonTables.cend(), [&connection](const QString &table) {
        return !connection.database().record(table).contains(QStringLiteral("avatar_locked"));
    });
}

bool SchemaManager::needsLabelNameUpgrade(const SqliteConnection &connection)
{
    return connection.database().record(QStringLiteral("label")).contains(QStringLiteral("cn_name"));
}

bool SchemaManager::needsMakerNameUpgrade(const SqliteConnection &connection)
{
    return connection.database().record(QStringLiteral("maker")).contains(QStringLiteral("cn_name"));
}

bool SchemaManager::initializeEmptyDatabase(SqliteConnection &connection, DatabaseKind kind,
                                            QString *errorMessage)
{
    if (!connection.isOpen() || connection.isReadOnly()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("初始化需要已打开的可写数据库");
        }
        return false;
    }
    if (!isEmpty(connection.database())) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("拒绝在非空数据库上执行初始化脚本");
        }
        return false;
    }

    const QString resourcePath = kind == DatabaseKind::Public
                                     ? QStringLiteral(":/sql/initPublicTable.sql")
                                     : QStringLiteral(":/sql/initPrivateTable.sql");
    if (!SqlScriptRunner::executeResource(connection.database(), resourcePath, errorMessage)) {
        return false;
    }
    if (kind == DatabaseKind::Public
        && !SqlScriptRunner::executeResource(connection.database(),
                                              QString::fromLatin1(kWorkCoverSourceSchema), errorMessage))
        return false;
    if (kind == DatabaseKind::Public
        && !SqlScriptRunner::executeResource(connection.database(),
                                              QString::fromLatin1(kWorkFanartSchema), errorMessage))
        return false;
    if (kind == DatabaseKind::Public
        && !SqlScriptRunner::executeResource(connection.database(),
                                              QStringLiteral(":/sql/work-all-info-view.sql"),
                                              errorMessage))
        return false;
    if (kind == DatabaseKind::Public
        && !SqlScriptRunner::executeResource(connection.database(),
                                              QStringLiteral(":/sql/init-content.sql"),
                                              errorMessage)) {
        return false;
    }
    if (kind == DatabaseKind::Public
        && !SqlScriptRunner::executeResource(connection.database(),
                                             QStringLiteral(":/sql/tag-type-translations.sql"),
                                             errorMessage))
        return false;
    return validateCurrentSchema(connection, kind, errorMessage);
}

bool SchemaManager::migrateToCurrent(SqliteConnection &connection, DatabaseKind kind,
                                     QString *errorMessage)
{
    if (!connection.isOpen() || connection.isReadOnly()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("迁移需要已打开的可写数据库");
        }
        return false;
    }
    if (isEmpty(connection.database())) {
        return initializeEmptyDatabase(connection, kind, errorMessage);
    }

    const QString currentVersion = connection.schemaVersion(errorMessage).trimmed();
    const bool completePublicV3 = kind == DatabaseKind::Public && currentVersion == requiredVersion(kind)
        && (needsWorkV3Upgrade(connection) || needsActressBirthplaceUpgrade(connection)
            || needsPersonAvatarLockUpgrade(connection) || needsTagLanguageUpgrade(connection)
            || needsTagGroupRemoval(connection)
            || needsTagTypeLanguageUpgrade(connection) || needsMakerNameUpgrade(connection)
            || needsLabelNameUpgrade(connection));
    if (currentVersion == requiredVersion(kind) && !completePublicV3) {
        return validateCurrentSchema(connection, kind, errorMessage);
    }
    if (kind == DatabaseKind::Public
        && (currentVersion == QStringLiteral("1.0") || currentVersion == QStringLiteral("2")
            || currentVersion == QStringLiteral("3") || completePublicV3)) {
        if (currentVersion == QStringLiteral("1.0") && !migratePublicFromV1(connection, errorMessage))
            return false;

        Transaction transaction(connection.database());
        if (!transaction.isActive())
            return setError(errorMessage, transaction.errorString());
        if (connection.schemaVersion(errorMessage) == QStringLiteral("2")) {
            if (!SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/public/v2-v3/migration.sql"), errorMessage)
                || !SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/tag-type-translations.sql"), errorMessage))
                return false;
        }
        if (needsActressBirthplaceUpgrade(connection)
            && !SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/public/v2-v3/actress-birthplace.sql"), errorMessage))
            return false;
        const auto columns = connection.database().record(QStringLiteral("work"));
        QSqlQuery addColumn(connection.database());
        for (const QString &table : kPersonTables) {
            if (!connection.database().record(table).contains(QStringLiteral("avatar_locked"))
                && !addColumn.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2")
                                       .arg(table, QString::fromLatin1(kAvatarLockColumn))))
                return setError(errorMessage, addColumn.lastError().text());
        }
        for (const QString &column : workV3Columns()) {
            if (!columns.contains(column)
                && !addColumn.exec(QStringLiteral("ALTER TABLE work ADD COLUMN %1 TEXT").arg(column)))
                return setError(errorMessage, addColumn.lastError().text());
        }
        if (!SqlScriptRunner::executeResource(connection.database(),
                                              QString::fromLatin1(kWorkCoverSourceSchema), errorMessage))
            return false;
        if (connection.database().record(QStringLiteral("work_cover_source")).contains(QStringLiteral("source"))) {
            QSqlQuery dropColumn(connection.database());
            if (!dropColumn.exec(QStringLiteral("ALTER TABLE work_cover_source DROP COLUMN source")))
                return setError(errorMessage, dropColumn.lastError().text());
        }
        if (!connection.database().record(QStringLiteral("work_cover_source")).contains(QStringLiteral("position"))
            && !addColumn.exec(QStringLiteral("ALTER TABLE work_cover_source ADD COLUMN position INTEGER NOT NULL DEFAULT 0")))
            return setError(errorMessage, addColumn.lastError().text());
        if (columns.contains(QStringLiteral("fcover_url"))) {
            QSqlQuery migrateCoverUrls(connection.database());
            if (!migrateCoverUrls.exec(QStringLiteral(
                    "INSERT INTO work_cover_source(work_id, url) "
                    "SELECT work_id, fcover_url FROM work WHERE trim(fcover_url) <> '' "
                    "ON CONFLICT(work_id, url) DO NOTHING"))
                || !migrateCoverUrls.exec(QStringLiteral("ALTER TABLE work DROP COLUMN fcover_url")))
                return setError(errorMessage, migrateCoverUrls.lastError().text());
        }
        if (!SqlScriptRunner::executeResource(connection.database(),
                                              QString::fromLatin1(kWorkFanartSchema), errorMessage))
            return false;
        if (columns.contains(QStringLiteral("fanart"))) {
            const auto script = SqlScriptRunner::readResource(
                QStringLiteral(":/sql/public/v2-v3/migrate-work-fanart.sql"), errorMessage);
            if (!script || !SqlScriptRunner::execute(
                    connection.database(), script->arg(QStringLiteral("main")), errorMessage))
                return false;
            if (!addColumn.exec(QStringLiteral("ALTER TABLE work DROP COLUMN fanart")))
                return setError(errorMessage, addColumn.lastError().text());
        }
        if (needsTagLanguageUpgrade(connection)
            && !addColumn.exec(QStringLiteral(
                "ALTER TABLE tag ADD COLUMN name_language TEXT CHECK (name_language IN ('zh_CN', 'zh_TW', 'ja', 'ko'))")))
            return setError(errorMessage, addColumn.lastError().text());
        if (needsTagGroupRemoval(connection)) {
            QSqlQuery dropColumn(connection.database());
            if (!dropColumn.exec(QStringLiteral("ALTER TABLE tag DROP COLUMN group_id")))
                return setError(errorMessage, dropColumn.lastError().text());
        }
        if (needsTagTypeLanguageUpgrade(connection)) {
            const auto typeColumns = connection.database().record(QStringLiteral("tag_type"));
            for (const QString &column : tagTypeLanguageColumns()) {
                if (!typeColumns.contains(column)
                    && !addColumn.exec(QStringLiteral("ALTER TABLE tag_type ADD COLUMN %1 TEXT").arg(column)))
                    return setError(errorMessage, addColumn.lastError().text());
            }
            if (!SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/tag-type-translations.sql"), errorMessage))
                return false;
        }
        if (needsMakerNameUpgrade(connection)
            && (!SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/public/v2-v3/maker-name.sql"), errorMessage)
                || !SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/work-all-info-view.sql"), errorMessage)))
            return false;
        if (needsLabelNameUpgrade(connection)
            && !SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/public/v2-v3/label-name.sql"), errorMessage))
            return false;
        if (currentVersion != requiredVersion(kind)
            && !SqlScriptRunner::executeResource(connection.database(),
                    QStringLiteral(":/sql/public/v3-v4/migration.sql"), errorMessage))
            return false;
        if (!validateCurrentSchema(connection, kind, errorMessage))
            return false;
        return transaction.commit() || setError(errorMessage, transaction.errorString());
    }

    if (kind == DatabaseKind::Private
        && (currentVersion == QStringLiteral("1.0") || currentVersion == QStringLiteral("1.1")
            || currentVersion == QStringLiteral("2")))
        return migratePrivateToV3(connection, currentVersion, errorMessage);

    return setError(errorMessage, QStringLiteral("不支持的数据库版本：%1（目标版本 %2）")
        .arg(currentVersion.isEmpty() ? QStringLiteral("未知") : currentVersion, requiredVersion(kind)));
}

bool SchemaManager::validateCurrentSchema(const SqliteConnection &connection, DatabaseKind kind,
                                          QString *errorMessage)
{
    if (!connection.isOpen()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("数据库尚未打开");
        }
        return false;
    }

    QSqlQuery integrityQuery(connection.database());
    if (!integrityQuery.exec(QStringLiteral("PRAGMA quick_check")) || !integrityQuery.next()
        || integrityQuery.value(0).toString().compare(QStringLiteral("ok"),
                                                      Qt::CaseInsensitive) != 0) {
        if (errorMessage != nullptr) {
            *errorMessage = integrityQuery.lastError().isValid()
                                ? QStringLiteral("数据库完整性检查失败：%1")
                                      .arg(integrityQuery.lastError().text())
                                : QStringLiteral("数据库完整性检查失败：%1")
                                      .arg(integrityQuery.value(0).toString());
        }
        return false;
    }

    QSqlQuery foreignKeyQuery(connection.database());
    if (!foreignKeyQuery.exec(QStringLiteral("PRAGMA foreign_key_check"))) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("外键检查无法执行：%1")
                                .arg(foreignKeyQuery.lastError().text());
        }
        return false;
    }
    if (foreignKeyQuery.next()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("检测到外键损坏：表 %1，第 %2 行，引用表 %3")
                                .arg(foreignKeyQuery.value(0).toString(),
                                     foreignKeyQuery.value(1).toString(),
                                     foreignKeyQuery.value(2).toString());
        }
        return false;
    }

    return validateStructure(connection, kind, errorMessage);
}

bool SchemaManager::validateStructure(const SqliteConnection &connection, DatabaseKind kind,
                                      QString *errorMessage)
{
    if (!connection.isOpen())
        return setError(errorMessage, QStringLiteral("数据库尚未打开"));
    const QStringList tableList = connection.database().tables(QSql::Tables);
    const QSet<QString> existingTables(tableList.cbegin(), tableList.cend());
    QStringList missingTables;
    for (const QString &requiredTable : requiredTables(kind)) {
        if (!existingTables.contains(requiredTable)) {
            missingTables.append(requiredTable);
        }
    }
    if (!missingTables.isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("数据库缺少必要表：%1").arg(missingTables.join(", "));
        }
        return false;
    }

    if (kind == DatabaseKind::Public && needsMakerNameUpgrade(connection))
        return setError(errorMessage, QStringLiteral("片商名称需要升级"));

    if (kind == DatabaseKind::Public && needsLabelNameUpgrade(connection))
        return setError(errorMessage, QStringLiteral("厂牌名称需要升级"));

    const QMap<QString, QStringList> columnRequirements = requiredColumns(kind);
    for (auto table = columnRequirements.cbegin(); table != columnRequirements.cend(); ++table) {
        QSqlQuery columnQuery(connection.database());
        if (!columnQuery.exec(QStringLiteral("PRAGMA table_info(\"%1\")").arg(table.key()))) {
            if (errorMessage != nullptr) {
                *errorMessage = columnQuery.lastError().text();
            }
            return false;
        }
        QSet<QString> existingColumns;
        while (columnQuery.next()) {
            existingColumns.insert(columnQuery.value(1).toString());
        }
        QStringList missingColumns;
        for (const QString &column : table.value()) {
            if (!existingColumns.contains(column)) {
                missingColumns.append(column);
            }
        }
        if (!missingColumns.isEmpty()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("表 %1 缺少必要字段：%2")
                                    .arg(table.key(), missingColumns.join(", "));
            }
            return false;
        }
    }

    const QString version = connection.schemaVersion(errorMessage).trimmed();
    if (version != requiredVersion(kind)) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("数据库版本 %1 与目标版本 %2 不一致")
                                .arg(version, requiredVersion(kind));
        }
        return false;
    }
    return true;
}

bool SchemaManager::isEmpty(const QSqlDatabase &database)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
            "SELECT 1 FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' LIMIT 1"))) {
        return false;
    }
    return !query.next();
}

bool SchemaManager::migratePublicFromV1(SqliteConnection &connection, QString *errorMessage)
{
    QSqlDatabase database = connection.database();
    if (!SqlScriptRunner::executeResource(database,
                                          QStringLiteral(":/sql/public/v1.0-v2/migration.sql"),
                                          errorMessage)) {
        return false;
    }

    if (!importConfigPublicReferences(database, errorMessage)) {
        return false;
    }

    QSqlQuery versionTableQuery(database);
    if (!versionTableQuery.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS db_version("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, version TEXT NOT NULL, "
            "applied_at DATETIME DEFAULT (datetime('now', 'localtime')), description TEXT)"))) {
        if (errorMessage != nullptr) {
            *errorMessage = versionTableQuery.lastError().text();
        }
        return false;
    }
    versionTableQuery.prepare(QStringLiteral(
        "INSERT INTO db_version(version, description) VALUES(?, ?)"));
    // Record the schema produced by this migration.
    versionTableQuery.addBindValue(QStringLiteral("2"));
    versionTableQuery.addBindValue(QStringLiteral("C++ 迁移器完成公共库 1.0 → 2"));
    if (!versionTableQuery.exec()) {
        if (errorMessage != nullptr) {
            *errorMessage = versionTableQuery.lastError().text();
        }
        return false;
    }
    return true;
}

bool SchemaManager::migratePrivateToV3(SqliteConnection &connection, const QString &version,
                                       QString *errorMessage)
{
    const QSqlDatabase database = connection.database();
    Transaction transaction(database);
    if (!transaction.isActive())
        return setError(errorMessage, transaction.errorString());

    if (version == QStringLiteral("1.0")
        && (!SqlScriptRunner::executeResource(
                database, QStringLiteral(":/sql/private/v1.0-v1.1/RBfavorite_actress.sql"),
                errorMessage)
            || !SqlScriptRunner::executeResource(
                database, QStringLiteral(":/sql/private/v1.0-v1.1/RBfavorite_work.sql"),
                errorMessage)))
        return false;

    if (version != QStringLiteral("2")
        && !SqlScriptRunner::executeResource(database,
            QStringLiteral(":/sql/private/v1.1-v2/migration.sql"), errorMessage))
        return false;
    if (!SqlScriptRunner::executeResource(database,
            QStringLiteral(":/sql/private/v2-v3/migration.sql"), errorMessage))
        return false;
    QString error;
    if (!CrawlTaskRepository(database).importLegacyTable(error))
        return setError(errorMessage, error);
    if (!validateCurrentSchema(connection, DatabaseKind::Private, errorMessage))
        return false;

    return transaction.commit() || setError(errorMessage, transaction.errorString());
}

} // namespace darkeye
