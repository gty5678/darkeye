#pragma once

#include <QList>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <optional>

namespace darkeye
{

enum class ReferenceKind
{
    Maker,
    Label,
    Series,
};

namespace reference_schema
{
QString tableName(ReferenceKind kind);
QString idColumn(ReferenceKind kind);
QString extraColumn(ReferenceKind kind);
bool hasChineseName(ReferenceKind kind);
} // namespace reference_schema

struct ReferenceRecord final
{
    ReferenceKind kind = ReferenceKind::Maker;
    qint64 id = 0;
    QString chineseName;
    QString japaneseName;
    QString aliases;
    QString detail;
    QString extra;
};

struct TagTypeRecord final
{
    qint64 id = 0;
    QString name;
    int order = 0;
    QString japaneseName;
    QString traditionalChineseName;
    QString koreanName;

    [[nodiscard]] QString displayName(const QString &language) const;
};

struct TagRecord final
{
    qint64 id = 0;
    QString name;
    std::optional<qint64> typeId;
    QString typeName;
    QString color = QStringLiteral("#cccccc");
    QString detail;
    std::optional<qint64> redirectTagId;
    QStringList aliases;
    QString nameLanguage;
    QMap<QString, QString> aliasLanguages;
    QString editSnapshot;

    [[nodiscard]] QString displayName(const QString &language) const;
};

struct TagDeletion final
{
    QString name;
    qint64 aliasCount = 0;
    qint64 workCount = 0;
    bool blocked = false;
    bool deleted = false;
};

struct MakerPrefixRecord final
{
    qint64 id = 0;
    QString prefix;
    qint64 makerId = 0;
    QString makerName;
};

class ReferenceRepository final
{
public:
    // A failed lookup must not be interpreted as a missing entity.
    [[nodiscard]] std::optional<bool> exists(ReferenceKind kind, qint64 id) const;
    explicit ReferenceRepository(QSqlDatabase database);

    [[nodiscard]] QList<ReferenceRecord> list(ReferenceKind kind,
                                              QString *errorMessage = nullptr) const;
    std::optional<qint64> create(const ReferenceRecord &record, QString *errorMessage = nullptr);
    bool update(const ReferenceRecord &record, QString *errorMessage = nullptr);
    bool remove(ReferenceKind kind, qint64 id, QString *errorMessage = nullptr);
    bool redirect(ReferenceKind kind, qint64 sourceId, qint64 targetId,
                  QString *errorMessage = nullptr);
    [[nodiscard]] std::optional<qint64> resolveTagId(qint64 tagId) const;
    [[nodiscard]] QList<TagRecord> listTags(QString *errorMessage = nullptr,
                                           const QString &typeLanguage = {}, bool forEditing = false) const;
    [[nodiscard]] QList<TagTypeRecord> listTagTypes(QString *errorMessage = nullptr) const;
    std::optional<qint64> createTag(const TagRecord &record, QString *errorMessage = nullptr);
    bool updateTag(const TagRecord &record, QString *errorMessage = nullptr,
                   const TagRecord *baseline = nullptr);
    [[nodiscard]] std::optional<TagDeletion> deleteUnreferencedTag(
        qint64 id, bool confirm, QString *errorMessage);
    bool renameTag(qint64 id, const QString &name, QString *errorMessage);
    bool updateTagColors(const QList<qint64> &tagIds, const QString &color,
                         QString *errorMessage = nullptr);
    bool removeTag(qint64 tagId, QString *errorMessage = nullptr, const TagRecord *baseline = nullptr);
    bool redirectTag(qint64 sourceId, qint64 targetId, QString *errorMessage = nullptr);
    std::optional<qint64> createTagType(const QString &name, int order,
                                        QString *errorMessage = nullptr);
    std::optional<qint64> createTagType(const TagTypeRecord &record,
                                       QString *errorMessage = nullptr);
    bool updateTagType(const TagTypeRecord &record, QString *errorMessage = nullptr);
    bool removeTagType(qint64 typeId, QString *errorMessage = nullptr);
    bool moveTagType(qint64 typeId, int offset, QString *errorMessage = nullptr);
    [[nodiscard]] QList<MakerPrefixRecord> listMakerPrefixes(QString *errorMessage = nullptr) const;
    std::optional<qint64> createMakerPrefix(const QString &prefix, qint64 makerId,
                                            QString *errorMessage = nullptr);
    bool updateMakerPrefix(const MakerPrefixRecord &record, QString *errorMessage = nullptr);
    bool removeMakerPrefix(qint64 id, QString *errorMessage = nullptr);
    [[nodiscard]] std::optional<qint64> findByName(ReferenceKind kind, const QString &name,
                                                   QString *errorMessage = nullptr) const;

private:
    QSqlDatabase m_database;
};

} // namespace darkeye
