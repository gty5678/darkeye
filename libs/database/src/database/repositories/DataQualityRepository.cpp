#include "database/repositories/DataQualityRepository.h"

#include <QDate>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>

namespace darkeye
{
namespace
{
template<typename Consumer>
void read(QSqlDatabase database, QString &error, const QString &sql, Consumer consume)
{
    if (!error.isEmpty())
        return;
    QSqlQuery query(database);
    query.setForwardOnly(true);
    if (query.exec(sql)) {
        while (query.next())
            consume(query);
    }
    if (query.lastError().isValid())
        error = query.lastError().text();
}
} // namespace

void DataQualityRepository::works(const std::function<void(const WorkQuality &)> &visit)
{
    read(m_database, m_error, QStringLiteral(
        "WITH actress_credits AS ("
        "SELECT DISTINCT r.work_id FROM work_actress_relation r JOIN actress USING (actress_id)), "
        "actor_credits AS ("
        "SELECT DISTINCT r.work_id FROM work_actor_relation r JOIN actor USING (actor_id)) "
        "SELECT w.work_id, w.serial_number, w.release_date, w.runtime, "
        "w.image_url, w.image2_url, w.cn_title, w.jp_title, w.zh_tw_title, w.ko_title, "
        "w.director, w.jp_story, w.cn_story, "
        "m.maker_id IS NOT NULL AS has_maker, l.label_id IS NOT NULL AS has_label, "
        "s.series_id IS NOT NULL AS has_series, "
        "ac.work_id IS NOT NULL AS has_actress, oc.work_id IS NOT NULL AS has_actor, "
        "EXISTS (SELECT 1 FROM work_tag_relation r JOIN tag USING (tag_id) WHERE r.work_id=w.work_id) AS has_tag, "
        "EXISTS (SELECT 1 FROM work_fanart f WHERE f.work_id=w.work_id) AS has_fanart "
        "FROM work w "
        "LEFT JOIN maker m ON m.maker_id=w.maker_id "
        "LEFT JOIN label l ON l.label_id=w.label_id "
        "LEFT JOIN series s ON s.series_id=w.series_id "
        "LEFT JOIN actress_credits ac ON ac.work_id=w.work_id "
        "LEFT JOIN actor_credits oc ON oc.work_id=w.work_id "
        "WHERE COALESCE(w.is_deleted, 0)=0 ORDER BY w.serial_number"),
        [&](const QSqlQuery &q) {
            const auto id = q.value(0).toLongLong();
            const auto name = q.value(1).toString();
            const auto date = q.value(2).toString().trimmed();
            const auto parsedDate = QDate::fromString(date, Qt::ISODate);
            const bool validDate = parsedDate.isValid() && parsedDate.toString(Qt::ISODate) == date;
            const bool hasRuntime = q.value(3).toLongLong() > 0;
            bool hasTitle = false;
            for (int column = 6; column <= 9; ++column)
                hasTitle |= !q.value(column).toString().trimmed().isEmpty();
            const bool hasChineseTitle = !q.value(6).toString().trimmed().isEmpty();
            const bool hasJapaneseTitle = !q.value(7).toString().trimmed().isEmpty();
            const bool hasDirector = !q.value(10).toString().trimmed().isEmpty();
            const bool hasJapaneseStory = !q.value(11).toString().trimmed().isEmpty();
            const bool hasChineseStory = !q.value(12).toString().trimmed().isEmpty();
            visit({id, name, date, q.value(4).toString(), q.value(5).toString(),
                   validDate, hasRuntime, hasTitle, hasChineseTitle, hasJapaneseTitle,
                   hasDirector, hasChineseStory, hasJapaneseStory,
                   q.value(QStringLiteral("has_actress")).toBool(), q.value(QStringLiteral("has_actor")).toBool(),
                   q.value(QStringLiteral("has_tag")).toBool(), q.value(QStringLiteral("has_maker")).toBool(),
                   q.value(QStringLiteral("has_label")).toBool(), q.value(QStringLiteral("has_series")).toBool(),
                   q.value(QStringLiteral("has_fanart")).toBool()});
        });
}

void DataQualityRepository::fanart(const std::function<void(qint64, QString, QString)> &visit)
{
    read(m_database, m_error, QStringLiteral(
        "SELECT w.work_id, w.serial_number, f.local_file FROM work_fanart f "
        "JOIN work w ON w.work_id=f.work_id WHERE COALESCE(w.is_deleted, 0)=0 "
        "AND NULLIF(TRIM(f.local_file), '') IS NOT NULL ORDER BY w.serial_number, f.position, f.fanart_id"),
        [&](const QSqlQuery &q) {
            visit(q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString().trimmed());
        });
}

PersonQuality DataQualityRepository::people(PersonKind kind)
{
    const auto table = kind == PersonKind::Actress ? QStringLiteral("actress") : QStringLiteral("actor");
    QMap<QString, QSet<qint64>> byName;
    QMap<qint64, QString> displayNames;
    QSet<qint64> unlinked;
    read(m_database, m_error, QStringLiteral(
        "WITH linked AS (SELECT DISTINCT r.%1_id FROM work_%1_relation r "
        "JOIN work w ON w.work_id=r.work_id WHERE COALESCE(w.is_deleted,0)=0) "
        "SELECT p.%1_id, n.jp, n.cn, n.en, n.kana, n.zh_tw, n.ko, linked.%1_id IS NULL "
        "FROM %1 p LEFT JOIN %1_name n ON p.%1_id=n.%1_id "
        "LEFT JOIN linked ON linked.%1_id=p.%1_id "
        "ORDER BY p.%1_id, n.name_type DESC, n.%1_name_id").arg(table),
        [&](const QSqlQuery &q) {
            const auto id = q.value(0).toLongLong();
            if (q.value(7).toBool())
                unlinked.insert(id);
            for (int column = 1; column <= 6; ++column) {
                const auto name = q.value(column).toString().simplified();
                if (name.isEmpty())
                    continue;
                if (!displayNames.contains(id))
                    displayNames.insert(id, name);
                byName[name.normalized(QString::NormalizationForm_KC).toCaseFolded()].insert(id);
            }
        });
    QMap<qint64, QStringList> matches;
    for (auto it = byName.cbegin(); it != byName.cend(); ++it) {
        if (it.value().size() > 1) {
            for (const auto id : it.value())
                matches[id].append(it.key());
        }
    }
    auto sortedIds = unlinked.values();
    std::sort(sortedIds.begin(), sortedIds.end());
    return {std::move(displayNames), std::move(matches), std::move(sortedIds)};
}

void DataQualityRepository::unclassifiedTags(const std::function<void(qint64, QString)> &visit)
{
    read(m_database, m_error, QStringLiteral(
        "SELECT t.tag_id, t.tag_name FROM tag t LEFT JOIN tag_type tt ON tt.tag_type_id=t.tag_type_id "
        "WHERE t.redirect_tag_id IS NULL AND tt.tag_type_id IS NULL ORDER BY t.tag_name"),
        [&](const QSqlQuery &q) {
            visit(q.value(0).toLongLong(), q.value(1).toString());
        });
}

void DataQualityRepository::brokenReferences(const std::function<void(QString, QString, QString)> &visit)
{
    read(m_database, m_error, QStringLiteral("PRAGMA foreign_key_check"), [&](const QSqlQuery &q) {
        const auto row = q.value(1);
        visit(row.isNull() ? q.value(0).toString() : QStringLiteral("%1 #%2").arg(q.value(0).toString(), row.toString()),
              q.value(2).toString(), q.value(3).toString());
    });
}
} // namespace darkeye
