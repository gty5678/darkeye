#include "database/Transaction.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace darkeye {

Transaction::Transaction(QSqlDatabase database, Mode mode)
    : m_database(std::move(database)), m_mode(mode)
{
    switch (m_mode) {
    case Mode::Deferred:
        m_active = m_database.transaction();
        if (!m_active)
            m_errorString = m_database.lastError().text();
        break;
    case Mode::Immediate:
        m_active = execute(QStringLiteral("BEGIN IMMEDIATE"));
        break;
    case Mode::Savepoint:
        m_savepoint = QStringLiteral("darkeye_") + QUuid::createUuid().toString(QUuid::Id128);
        m_active = execute(QStringLiteral("SAVEPOINT ") + m_savepoint);
        break;
    }
}

Transaction::~Transaction()
{
    rollback();
}

bool Transaction::execute(const QString &sql)
{
    QSqlQuery query(m_database);
    if (query.exec(sql))
        return true;
    m_errorString = query.lastError().text();
    return false;
}

bool Transaction::isActive() const noexcept
{
    return m_active;
}

const QString &Transaction::errorString() const noexcept
{
    return m_errorString;
}

bool Transaction::isActive(QString *errorMessage) const
{
    if (!m_active && errorMessage)
        *errorMessage = m_errorString;
    return m_active;
}

bool Transaction::commit(QString *errorMessage)
{
    if (!isActive(errorMessage)) {
        return false;
    }
    const bool committed = m_mode == Mode::Savepoint
        ? execute(QStringLiteral("RELEASE ") + m_savepoint) : m_database.commit();
    if (!committed) {
        if (m_mode != Mode::Savepoint)
            m_errorString = m_database.lastError().text();
        if (errorMessage)
            *errorMessage = m_errorString;
        return false;
    }
    m_active = false;
    return true;
}

void Transaction::rollback()
{
    if (m_active) {
        if (m_mode == Mode::Savepoint) {
            if (execute(QStringLiteral("ROLLBACK TO ") + m_savepoint))
                execute(QStringLiteral("RELEASE ") + m_savepoint);
        } else {
            m_database.rollback();
        }
        m_active = false;
    }
}

} // namespace darkeye

