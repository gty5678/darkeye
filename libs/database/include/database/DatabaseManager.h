#pragma once

#include "settings/Paths.h"
#include "database/SqliteConnection.h"

#include <QString>

#include <functional>

namespace darkeye {

enum class DatabaseKind;

struct DatabaseStartupInfo
{
    bool createdPublic = false;
    bool createdPrivate = false;
    bool migratedPublic = false;
    bool migratedPrivate = false;

    [[nodiscard]] bool anyCreated() const noexcept { return createdPublic || createdPrivate; }
    [[nodiscard]] bool anyMigrated() const noexcept { return migratedPublic || migratedPrivate; }
};

// Invoked before a known slow database path starts (creating an empty schema
// or migrating an existing database) so callers can present feedback.
using DatabaseSlowPathCallback = std::function<void(DatabaseKind kind, bool migrating)>;

class DatabaseManager final
{
public:
    bool initialize(const settings::Paths &paths, QString *errorMessage = nullptr,
                    DatabaseStartupInfo *startupInfo = nullptr,
                    const DatabaseSlowPathCallback &slowPath = {});
    bool initialize(QString *errorMessage = nullptr);

    [[nodiscard]] static bool peopleLibraryEmpty(const QSqlDatabase &database);
    static bool importPeopleSeed(const QSqlDatabase &database, const settings::Paths &paths,
                                 const QString &directory, QString *errorMessage = nullptr);

    [[nodiscard]] SqliteConnection &publicConnection() noexcept;
    [[nodiscard]] SqliteConnection &privateConnection() noexcept;

private:
    bool prepareDatabase(SqliteConnection &connection, const QString &databasePath,
                         const QString &backupDirectory, DatabaseKind kind,
                         QString *errorMessage, DatabaseStartupInfo *startupInfo,
                         const DatabaseSlowPathCallback &slowPath);

    SqliteConnection m_publicConnection;
    SqliteConnection m_privateConnection;
};

} // namespace darkeye
