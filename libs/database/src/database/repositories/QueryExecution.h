#pragma once

#include <QSqlError>
#include <QSqlQuery>

namespace darkeye::querySql
{

inline bool execute(QSqlQuery &query, QString *errorMessage)
{
    if (query.exec())
        return true;
    if (errorMessage)
        *errorMessage = query.lastError().text();
    return false;
}

inline bool executeRequiredUpdate(QSqlQuery &query, QString *errorMessage, const QString &missing)
{
    if (query.exec() && query.numRowsAffected() != 0)
        return true;
    if (errorMessage) {
        const QString detail = query.lastError().text();
        *errorMessage = detail.isEmpty() ? missing : detail;
    }
    return false;
}

} // namespace darkeye::querySql
