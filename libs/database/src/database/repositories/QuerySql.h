#pragma once

#include "domain/QueryCondition.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>
#include <QVariantList>

namespace darkeye::querySql
{

struct Clause final
{
    QString sql;
    QVariantList values;
};

template <typename Ids>
void restrictToIds(Clause &clause, const QString &idColumn, const Ids &ids, bool exclude = false)
{
    if (ids.isEmpty()) {
        if (!exclude) clause.sql += QStringLiteral(" AND 0");
        return;
    }

    // Keep large ID sets within SQLite's host-parameter limit.
    QJsonArray array;
    for (const qint64 id : ids) array.append(id);
    clause.sql += QStringLiteral(" AND %1 %2 (SELECT value FROM json_each(?))")
                      .arg(idColumn, exclude ? QStringLiteral("NOT IN") : QStringLiteral("IN"));
    clause.values.append(QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

template <typename Criteria, typename AppendCriteria>
QString conditionSql(const QueryCondition<Criteria> &condition, QVariantList &values,
                     const AppendCriteria &appendCriteria)
{
    if (const auto *criteria = std::get_if<Criteria>(&condition.expression)) {
        // A NULL comparison fails the leaf, so negating it includes the row.
        Clause clause{QStringLiteral("COALESCE((1"), {}};
        appendCriteria(clause, *criteria);
        values += clause.values;
        return clause.sql + QStringLiteral("), 0)");
    }

    using Group = typename QueryCondition<Criteria>::Group;
    const auto &group = std::get<Group>(condition.expression);
    const bool all = group.operation == Group::Operation::All;
    const bool negate = group.operation == Group::Operation::None;
    if (group.children.isEmpty())
        return all || negate ? QStringLiteral("1") : QStringLiteral("0");

    QStringList children;
    children.reserve(group.children.size());
    for (const auto &child : group.children)
        children.append(conditionSql(child, values, appendCriteria));
    const QString expression = u'(' + children.join(all ? QStringLiteral(" AND ") : QStringLiteral(" OR ")) + u')';
    return negate ? QStringLiteral("NOT ") + expression : expression;
}

} // namespace darkeye::querySql
