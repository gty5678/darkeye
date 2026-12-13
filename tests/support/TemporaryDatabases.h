#pragma once

#include "database/SchemaManager.h"

#include <QTemporaryDir>

namespace darkeye::test
{

struct TemporaryDatabases
{
    QTemporaryDir directory;
    SqliteConnection publicConnection;
    SqliteConnection privateConnection;

    bool initialize(QString *error)
    {
        if (!directory.isValid()) {
            *error = directory.errorString();
            return false;
        }
        return publicConnection.open(directory.filePath(QStringLiteral("public.db")), false, error)
            && privateConnection.open(directory.filePath(QStringLiteral("private.db")), false, error)
            && SchemaManager::initializeEmptyDatabase(publicConnection, DatabaseKind::Public, error)
            && SchemaManager::initializeEmptyDatabase(privateConnection, DatabaseKind::Private, error);
    }
};

} // namespace darkeye::test
