#include "database/Transaction.h"

#include <QSqlError>
#include <QFileInfo>
#include <QSqlQuery>
#include <QUuid>
#include <QUrl>
#include <utility>

namespace darkeye {

// Connections are thread-affine. Only the outer commit may expose nested writes.
static thread_local QHash<QString, Transaction *> activeTransactions;

static QString fileIdentity(const QString &path)
{
    const QFileInfo file(path);
    const QString canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? file.absoluteFilePath() : canonical;
}

DatabaseChanges &DatabaseChanges::instance()
{
    static DatabaseChanges source;
    return source;
}

QString DatabaseChanges::identity(const QSqlDatabase &db)
{
    if (!db.isValid()) return {};
    const auto path = db.databaseName();
    if (path.isEmpty() || path == QStringLiteral(":memory:")) return db.connectionName();
    // Existing-only connections use a SQLite file URI with ?mode=rw.
    if (path.startsWith("file:") && db.connectOptions().contains("QSQLITE_OPEN_URI"))
        return fileIdentity(QUrl(path).toLocalFile());
    return fileIdentity(path);
}

void DatabaseChanges::record(const QSqlDatabase &db, WorkspaceChanges flags, qint64 workId)
{
    if (auto *transaction = activeTransactions.value(db.connectionName())) {
        transaction->m_changes.add(flags, workId);
        return;
    }
    DataChangeSet changes;
    changes.add(flags, workId);
    emit instance().committed(identity(db), changes);
}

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
    if (m_active) {
        auto &current = activeTransactions[m_database.connectionName()];
        m_outer = std::exchange(current, this);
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

void Transaction::recordAttached(const QString &path, WorkspaceChanges flags)
{
    if (m_active && flags)
        m_attached[fileIdentity(path)].add(flags);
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
    if (m_outer) {
        activeTransactions[m_database.connectionName()] = m_outer;
        m_outer->m_changes.merge(m_changes);
        for (auto it = m_attached.cbegin(); it != m_attached.cend(); ++it)
            m_outer->m_attached[it.key()].merge(it.value());
    } else {
        activeTransactions.remove(m_database.connectionName());
        if (m_changes.flags)
            emit DatabaseChanges::instance().committed(DatabaseChanges::identity(m_database), m_changes);
        for (auto it = m_attached.cbegin(); it != m_attached.cend(); ++it)
            emit DatabaseChanges::instance().committed(it.key(), it.value());
    }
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
        if (m_outer) activeTransactions[m_database.connectionName()] = m_outer;
        else activeTransactions.remove(m_database.connectionName());
        m_active = false;
    }
}

} // namespace darkeye

