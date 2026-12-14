#pragma once

#include "database/DataChangeSet.h"
#include <QString>

namespace darkeye {

class Transaction final
{
public:
    enum class Mode { Deferred, Immediate, Savepoint };

    explicit Transaction(QSqlDatabase database, Mode mode = Mode::Deferred);
    ~Transaction();

    Transaction(const Transaction &) = delete;
    Transaction &operator=(const Transaction &) = delete;

    [[nodiscard]] bool isActive() const noexcept;
    [[nodiscard]] bool isActive(QString *errorMessage) const;
    [[nodiscard]] const QString &errorString() const noexcept;
    bool commit(QString *errorMessage = nullptr);
    void rollback();

private:
    friend class DatabaseChanges;
    Transaction *m_outer = nullptr;
    DataChangeSet m_changes;
    bool execute(const QString &sql);

    QSqlDatabase m_database;
    Mode m_mode;
    QString m_savepoint;
    bool m_active = false;
    QString m_errorString;
};

} // namespace darkeye

