#pragma once

#include "database/SqliteConnection.h"

#include <QString>
#include <QStringList>

namespace darkeye {

enum class DatabaseKind
{
    Public,
    Private,
};

class SchemaManager final
{
public:
    static QString requiredVersion(DatabaseKind kind);
    static QStringList requiredTables(DatabaseKind kind);
    static bool needsWorkV3Upgrade(const SqliteConnection &connection);
    static bool needsPersonAvatarLockUpgrade(const SqliteConnection &connection);
    static bool needsActressBirthplaceUpgrade(const SqliteConnection &connection);
    static bool needsTagLanguageUpgrade(const SqliteConnection &connection);
    static bool needsTagGroupRemoval(const SqliteConnection &connection);
    static bool needsLabelNameUpgrade(const SqliteConnection &connection);
    static bool needsMakerNameUpgrade(const SqliteConnection &connection);
    static bool needsTagTypeLanguageUpgrade(const SqliteConnection &connection);

    static bool initializeEmptyDatabase(SqliteConnection &connection, DatabaseKind kind,
                                        QString *errorMessage = nullptr);
    static bool migrateToCurrent(SqliteConnection &connection, DatabaseKind kind,
                                 QString *errorMessage = nullptr);
    // Check schema only. Desktop maintenance also runs integrity and foreign-key scans.
    static bool validateStructure(const SqliteConnection &connection, DatabaseKind kind,
                                  QString *errorMessage = nullptr);
    static bool validateCurrentSchema(const SqliteConnection &connection, DatabaseKind kind,
                                      QString *errorMessage = nullptr);

private:
    static bool isEmpty(const QSqlDatabase &database);
    static bool migratePublicFromV1(SqliteConnection &connection, QString *errorMessage);
    static bool migratePrivateToV3(SqliteConnection &connection, const QString &version,
                                   QString *errorMessage);
};

} // namespace darkeye

