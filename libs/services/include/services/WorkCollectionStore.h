#pragma once

#include "services/WorkQueryService.h"

#include <QUuid>

namespace darkeye
{

struct WorkCollection final
{
    QUuid id;
    QString name;
    WorkQuery query;
};

class WorkCollectionStore final
{
public:
    explicit WorkCollectionStore(QString settingsFile);

    [[nodiscard]] QList<WorkCollection> list() const;
    [[nodiscard]] std::optional<WorkCollection> find(const QUuid &id) const;
    [[nodiscard]] std::optional<QUuid> add(const QString &name, const WorkQuery &query) const;
    [[nodiscard]] bool remove(const QUuid &id) const;

private:
    QString m_settingsFile;
};

} // namespace darkeye
