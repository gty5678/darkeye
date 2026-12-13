#include "database/repositories/WorkRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QSqlQuery>
#include <utility>

namespace
{

QList<darkeye::NamedIdOption> queryNamedOptions(const QSqlDatabase &database,
                                                const QString &table,
                                                const QString &idColumn)
{
    QSqlQuery query(database);
    const QString chineseName = table == QStringLiteral("series")
        ? QStringLiteral("cn_name") : QStringLiteral("NULL");
    query.prepare(QStringLiteral(
        "SELECT %1,COALESCE(NULLIF(%3,''),jp_name,''),COALESCE(%3,''),"
        "COALESCE(jp_name,''),COALESCE(aliases,'') FROM %2 ORDER BY 2 COLLATE NOCASE")
                      .arg(idColumn, table, chineseName));
    QList<darkeye::NamedIdOption> options;
    if (!query.exec()) return options;
    while (query.next())
    {
        darkeye::NamedIdOption option;
        option.id = query.value(0).toLongLong();
        option.name = query.value(1).toString();
        option.chineseName = query.value(2).toString();
        option.japaneseName = query.value(3).toString();
        option.aliases = query.value(4).toString().split(',', Qt::SkipEmptyParts);
        for (QString &alias : option.aliases) alias = alias.trimmed();
        options.append(std::move(option));
    }
    return options;
}

QStringList queryStringList(const QSqlDatabase &database, const QString &sql)
{
    QSqlQuery query(database);
    QStringList values;
    if (!query.exec(sql))
    {
        return values;
    }
    while (query.next())
    {
        const QString value = query.value(0).toString().trimmed();
        if (!value.isEmpty())
            values.append(value);
    }
    return values;
}

QStringList personSuggestions(const QSqlDatabase &database, const QString &table)
{
    return queryStringList(database, QStringLiteral(
        "SELECT COALESCE(NULLIF(cn,''), NULLIF(jp,''), NULLIF(en,''), kana) FROM %1 "
        "UNION SELECT zh_tw FROM %1 WHERE zh_tw IS NOT NULL "
        "UNION SELECT ko FROM %1 WHERE ko IS NOT NULL ORDER BY 1 COLLATE NOCASE").arg(table));
}

} // namespace

namespace darkeye
{

QStringList WorkRepository::serialSuggestions() const
{
    return queryStringList(m_database,
                           QStringLiteral("SELECT serial_number FROM work WHERE is_deleted=0 ORDER "
                                          "BY serial_number COLLATE NOCASE"));
}

QStringList WorkRepository::actressSuggestions() const
{
    return personSuggestions(m_database, QStringLiteral("actress_name"));
}

QStringList WorkRepository::actorSuggestions() const
{
    return personSuggestions(m_database, QStringLiteral("actor_name"));
}

QStringList WorkRepository::directorSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT DISTINCT director FROM work WHERE director IS NOT NULL AND director<>'' "
            "ORDER BY director COLLATE NOCASE"));
}

QStringList WorkRepository::makerSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT jp_name FROM maker ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::labelSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT jp_name FROM label ORDER BY 1 COLLATE NOCASE"));
}

QStringList WorkRepository::seriesSuggestions() const
{
    return queryStringList(
        m_database,
        QStringLiteral(
            "SELECT COALESCE(NULLIF(cn_name,''), jp_name) FROM series ORDER BY 1 COLLATE NOCASE"));
}

QList<NamedIdOption> WorkRepository::makerOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("maker"), QStringLiteral("maker_id"));
}

QList<NamedIdOption> WorkRepository::labelOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("label"), QStringLiteral("label_id"));
}

QList<NamedIdOption> WorkRepository::seriesOptions() const
{
    return queryNamedOptions(m_database, QStringLiteral("series"), QStringLiteral("series_id"));
}

QList<TagOption> WorkRepository::tagOptions() const
{
    const QString language = settings::activeInterfaceLocale();
    const auto records = ReferenceRepository(m_database).listTags(nullptr, language);
    QList<TagOption> options;
    options.reserve(records.size());
    for (const auto &record : records)
    {
        const QString displayName = record.displayName(language);
        auto aliases = record.aliases;
        if (displayName != record.name)
        {
            aliases.removeAll(displayName);
            aliases.append(record.name);
        }
        options.append({record.id, displayName,
                        record.typeName.isEmpty()
                            ? QCoreApplication::translate("Darkeye", "未分类") : record.typeName,
                        record.color, record.detail, aliases,
                        record.typeId});
    }
    return options;
}

} // namespace darkeye
