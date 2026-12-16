#pragma once

#include "domain/Person.h"
#include <QMap>
#include <QSqlDatabase>
#include <functional>

namespace darkeye
{
struct WorkQuality
{
    qint64 id;
    QString serial;
    QString date;
    QString cover;
    QString alternateCover;
    bool validDate;
    bool hasRuntime;
    bool hasTitle;
    bool hasChineseTitle;
    bool hasJapaneseTitle;
    bool hasDirector;
    bool hasChineseStory;
    bool hasJapaneseStory;
    bool hasActress;
    bool hasActor;
    bool hasTag;
    bool hasMaker;
    bool hasLabel;
    bool hasSeries;
    bool hasFanart;
};

struct PersonQuality
{
    QMap<qint64, QString> displayNames;
    QMap<qint64, QStringList> duplicates;
    QList<qint64> unlinked;
};

// Stream large work and image sets. The caller resolves media paths and
// translates issues, while this repository owns the schema and normalization.
class DataQualityRepository final
{
public:
    explicit DataQualityRepository(QSqlDatabase database) : m_database(database) {}

    void works(const std::function<void(const WorkQuality &)> &visit);
    void fanart(const std::function<void(qint64, QString, QString)> &visit);
    PersonQuality people(PersonKind kind);
    void unclassifiedTags(const std::function<void(qint64, QString)> &visit);
    void brokenReferences(const std::function<void(QString, QString, QString)> &visit);
    QString error() const { return m_error; }

private:
    QSqlDatabase m_database;
    QString m_error;
};
} // namespace darkeye
