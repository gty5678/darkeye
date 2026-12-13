#include "ui/dialogs/AddSexualArousalDialog.h"

#include "database/repositories/PrivateRepository.h"
#include "PersonalRecordFields.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/theme/IconProvider.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGridLayout>
#include <QMessageBox>
#include <QTime>

namespace darkeye
{

AddSexualArousalDialog::AddSexualArousalDialog(QSqlDatabase privateDatabase, QWidget *parent)
    : QDialog(parent), m_privateDatabase(std::move(privateDatabase))
{
    setObjectName(QStringLiteral("AddSexualArousalDialog"));
    setWindowTitle(QCoreApplication::translate("Darkeye", "添加无意识性器官唤醒记录"));
    setWindowIcon(IconProvider::builtIn(QStringLiteral("square_pen")));
    resize(300, 300);

    QDateTime sixAmToday = QDateTime::currentDateTime();
    sixAmToday.setTime(QTime(6, 0));
    PersonalRecordFields fields(this, sixAmToday);
    m_comment = fields.comment;
    m_dateTime = fields.dateTime;
    connect(fields.commit, &QPushButton::clicked, this, &AddSexualArousalDialog::commit);

    auto *layout = new QGridLayout(this);
    fields.addTo(layout, 0);
}

void AddSexualArousalDialog::commit()
{
    QString errorMessage;
    PrivateRepository repository(m_privateDatabase);
    if (!repository.addSexualArousalRecord(
            m_dateTime->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
            m_comment->toPlainText(), &errorMessage))
    {
        QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"),
                                 QCoreApplication::translate("Darkeye", "提交失败\n%1").arg(errorMessage));
        return;
    }

    QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"), QCoreApplication::translate("Darkeye", "成功提交一次记录"));
    emit recordAdded();
    accept();
}

} // namespace darkeye
