#pragma once

#include "domain/Person.h"

#include <QDialog>
#include <QSqlDatabase>

class QLineEdit;

namespace darkeye
{

class AddPersonDialog final : public QDialog
{
    Q_OBJECT

public:
    AddPersonDialog(PersonKind kind, QSqlDatabase publicDatabase, QWidget *parent = nullptr);

signals:
    void personAdded(qint64 personId);

private slots:
    void submit();
    void searchJapaneseName();

private:
    PersonKind m_kind;
    QSqlDatabase m_publicDatabase;
    QLineEdit *m_chineseName = nullptr;
    QLineEdit *m_japaneseName = nullptr;
};

} // namespace darkeye
