#include "services/WorkCollectionStore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <algorithm>
#include <limits>
#include <utility>

namespace darkeye
{
namespace
{
constexpr int formatVersion = 1;
const QString collectionGroup = QStringLiteral("workCollections");

const std::pair<QString, QString WorkCriteria::*> textFields[]{
    {QStringLiteral("keyword"), &WorkCriteria::keyword},
    {QStringLiteral("serialNumber"), &WorkCriteria::serialNumber},
    {QStringLiteral("title"), &WorkCriteria::title},
    {QStringLiteral("story"), &WorkCriteria::chineseStory},
    {QStringLiteral("notes"), &WorkCriteria::notes},
    {QStringLiteral("director"), &WorkCriteria::director},
    {QStringLiteral("actress"), &WorkCriteria::actressName},
    {QStringLiteral("actor"), &WorkCriteria::actorName},
    {QStringLiteral("tag"), &WorkCriteria::tagName},
    {QStringLiteral("maker"), &WorkCriteria::makerName},
    {QStringLiteral("label"), &WorkCriteria::labelName},
    {QStringLiteral("series"), &WorkCriteria::seriesName}
};

const std::pair<QString, std::optional<qint64> WorkCriteria::*> referenceFields[]{
    {QStringLiteral("makerId"), &WorkCriteria::makerId},
    {QStringLiteral("labelId"), &WorkCriteria::labelId},
    {QStringLiteral("seriesId"), &WorkCriteria::seriesId},
    {QStringLiteral("actorId"), &WorkCriteria::actorId}
};

const std::pair<QString, QList<qint64> WorkCriteria::*> idListFields[]{
    {QStringLiteral("tagIds"), &WorkCriteria::tagIds},
    {QStringLiteral("includedWorkIds"), &WorkCriteria::includedWorkIds}
};

const std::pair<QString, bool WorkCriteria::*> flagFields[]{
    {QStringLiteral("restrictToIncludedWorkIds"), &WorkCriteria::restrictToIncludedWorkIds},
    {QStringLiteral("requireLocalVideo"), &WorkCriteria::requireLocalVideo}
};

QJsonObject encodeCriteria(const WorkCriteria &criteria)
{
    QJsonObject object;
    for (const auto &[key, field] : textFields)
        if (!(criteria.*field).isEmpty()) object.insert(key, criteria.*field);
    for (const auto &[key, field] : referenceFields)
        if (const auto id = criteria.*field) object.insert(key, QString::number(*id));
    for (const auto &[key, field] : idListFields) {
        if ((criteria.*field).isEmpty()) continue;
        QJsonArray ids;
        for (const qint64 id : criteria.*field) ids.append(QString::number(id));
        object.insert(key, ids);
    }
    for (const auto &[key, field] : flagFields)
        if (criteria.*field) object.insert(key, true);
    return object;
}

std::optional<WorkCriteria> decodeCriteria(const QJsonValue &value)
{
    if (!value.isObject()) return std::nullopt;
    const auto object = value.toObject();
    WorkCriteria criteria;
    for (const auto &[key, field] : textFields) {
        const auto item = object.value(key);
        if (item.isUndefined()) continue;
        if (!item.isString()) return std::nullopt;
        criteria.*field = item.toString();
    }
    for (const auto &[key, field] : referenceFields) {
        const auto item = object.value(key);
        if (item.isUndefined()) continue;
        bool ok = false;
        const qint64 id = item.toString().toLongLong(&ok);
        if (!ok) return std::nullopt;
        criteria.*field = id;
    }
    for (const auto &[key, field] : idListFields) {
        const auto item = object.value(key);
        if (item.isUndefined()) continue;
        if (!item.isArray()) return std::nullopt;
        for (const auto &entry : item.toArray()) {
            bool ok = false;
            const qint64 id = entry.toString().toLongLong(&ok);
            if (!ok) return std::nullopt;
            (criteria.*field).append(id);
        }
    }
    for (const auto &[key, field] : flagFields) {
        const auto item = object.value(key);
        if (item.isUndefined()) continue;
        if (!item.isBool()) return std::nullopt;
        criteria.*field = item.toBool();
    }
    return criteria;
}

using Group = WorkCondition::Group;
const QStringList groupNames{QStringLiteral("all"), QStringLiteral("any"), QStringLiteral("none")};

QJsonObject encodeCondition(const WorkCondition &condition)
{
    if (const auto *criteria = std::get_if<WorkCriteria>(&condition.expression))
        return {{QStringLiteral("criteria"), encodeCriteria(*criteria)}};
    const auto &group = std::get<Group>(condition.expression);
    QJsonArray children;
    for (const auto &child : group.children) children.append(encodeCondition(child));
    return {{QStringLiteral("op"), groupNames.at(static_cast<int>(group.operation))},
            {QStringLiteral("children"), children}};
}

std::optional<WorkCondition> decodeCondition(const QJsonValue &value)
{
    if (!value.isObject()) return std::nullopt;
    const auto object = value.toObject();
    if (object.contains(QStringLiteral("criteria"))) {
        auto criteria = decodeCriteria(object.value(QStringLiteral("criteria")));
        if (!criteria) return std::nullopt;
        return WorkCondition{std::move(*criteria)};
    }
    const auto operation = groupNames.indexOf(object.value(QStringLiteral("op")).toString());
    const auto children = object.value(QStringLiteral("children"));
    if (operation < 0 || !children.isArray()) return std::nullopt;
    Group group{static_cast<Group::Operation>(operation), {}};
    for (const auto &child : children.toArray()) {
        auto condition = decodeCondition(child);
        if (!condition) return std::nullopt;
        group.children.append(std::move(*condition));
    }
    return WorkCondition{std::move(group)};
}

std::optional<WorkCollection> decodeCollection(const QUuid &id, const QByteArray &data)
{
    const auto object = QJsonDocument::fromJson(data).object();
    if (object.value(QStringLiteral("version")).toInt() != formatVersion) return std::nullopt;
    const auto name = object.value(QStringLiteral("name")).toString().trimmed();
    auto criteria = decodeCriteria(object.value(QStringLiteral("criteria")));
    const int scope = object.value(QStringLiteral("scope")).toInt(-1);
    const int order = object.value(QStringLiteral("order")).toInt(-1);
    const qint64 seed = object.value(QStringLiteral("seed")).toInteger(-1);
    const qint64 seed2 = object.value(QStringLiteral("seed2")).toInteger(-1);
    if (name.isEmpty() || !criteria || scope < 0
        || scope > static_cast<int>(WorkQueryScope::SmallOriginalCoverWithUpscale)
        || order < 0 || order > static_cast<int>(WorkSortOrder::ActressAgeDescending)
        || seed < 0 || seed > std::numeric_limits<quint32>::max()
        || seed2 < 0 || seed2 > std::numeric_limits<quint32>::max())
        return std::nullopt;

    WorkQuery query;
    static_cast<WorkCriteria &>(query.filters) = std::move(*criteria);
    query.scope = static_cast<WorkQueryScope>(scope);
    query.filters.order = static_cast<WorkSortOrder>(order);
    query.filters.randomSeed = static_cast<quint32>(seed);
    query.filters.randomSeed2 = static_cast<quint32>(seed2);
    if (object.contains(QStringLiteral("condition"))) {
        query.filters.condition = decodeCondition(object.value(QStringLiteral("condition")));
        if (!query.filters.condition) return std::nullopt;
    }
    return WorkCollection{id, name, std::move(query)};
}
} // namespace

WorkCollectionStore::WorkCollectionStore(QString settingsFile)
    : m_settingsFile(std::move(settingsFile))
{
}

QList<WorkCollection> WorkCollectionStore::list() const
{
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(collectionGroup);
    QList<WorkCollection> collections;
    for (const auto &key : settings.childKeys()) {
        const QUuid id(key);
        if (id.isNull()) continue;
        if (auto collection = decodeCollection(id, settings.value(key).toByteArray()))
            collections.append(std::move(*collection));
    }
    std::stable_sort(collections.begin(), collections.end(), [](const auto &left, const auto &right) {
        return left.name.localeAwareCompare(right.name) < 0;
    });
    return collections;
}

std::optional<WorkCollection> WorkCollectionStore::find(const QUuid &id) const
{
    if (id.isNull()) return std::nullopt;
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(collectionGroup);
    return decodeCollection(id, settings.value(id.toString(QUuid::WithoutBraces)).toByteArray());
}

std::optional<QUuid> WorkCollectionStore::add(const QString &name, const WorkQuery &query) const
{
    if (name.trimmed().isEmpty()) return std::nullopt;
    const auto &search = query.filters;
    QJsonObject object{
        {QStringLiteral("version"), formatVersion},
        {QStringLiteral("name"), name.trimmed()},
        {QStringLiteral("scope"), static_cast<int>(query.scope)},
        {QStringLiteral("order"), static_cast<int>(search.order)},
        {QStringLiteral("seed"), static_cast<qint64>(search.randomSeed)},
        {QStringLiteral("seed2"), static_cast<qint64>(search.randomSeed2)},
        {QStringLiteral("criteria"), encodeCriteria(search)}
    };
    if (search.condition) object.insert(QStringLiteral("condition"), encodeCondition(*search.condition));

    const auto id = QUuid::createUuid();
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(collectionGroup);
    settings.setValue(id.toString(QUuid::WithoutBraces), QJsonDocument(object).toJson(QJsonDocument::Compact));
    settings.sync();
    if (settings.status() != QSettings::NoError) return std::nullopt;
    return id;
}

bool WorkCollectionStore::remove(const QUuid &id) const
{
    if (id.isNull()) return false;
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(collectionGroup);
    settings.remove(id.toString(QUuid::WithoutBraces));
    settings.sync();
    return settings.status() == QSettings::NoError;
}

} // namespace darkeye
