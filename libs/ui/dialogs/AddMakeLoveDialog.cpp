#include "ui/dialogs/AddMakeLoveDialog.h"

#include "database/repositories/PrivateRepository.h"
#include "PersonalRecordFields.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/RatingSelector.h"
#include "darkeye_ui/theme/IconProvider.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGridLayout>
#include <QMessageBox>
#include <QTime>

namespace darkeye
{

AddMakeLoveDialog::AddMakeLoveDialog(QSqlDatabase privateDatabase, QWidget *parent)
    : QDialog(parent), m_privateDatabase(std::move(privateDatabase))
{
    setObjectName(QStringLiteral("AddMakeLoveDialog"));
    setWindowTitle(QCoreApplication::translate("Darkeye", "添加做爱记录"));
    setWindowIcon(IconProvider::builtIn(QStringLiteral("square_pen")));
    resize(300, 300);

    auto *ratingLabel = new DesignLabel(QCoreApplication::translate("Darkeye", "评分"), this);
    m_rating = new RatingSelector(this);
    m_rating->setObjectName(QStringLiteral("ratingInput"));

    PersonalRecordFields fields(this);
    m_comment = fields.comment;
    m_dateTime = fields.dateTime;
    connect(fields.commit, &QPushButton::clicked, this, &AddMakeLoveDialog::commit);

    auto *layout = new QGridLayout(this);
    layout->addWidget(ratingLabel, 0, 0, Qt::AlignRight);
    layout->addWidget(m_rating, 0, 1);
    fields.addTo(layout, 1);
}

void AddMakeLoveDialog::commit()
{
    const int rating = m_rating->rating();
    if (rating == 0)
    {
        QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"), QCoreApplication::translate("Darkeye", "请打分"));
        return;
    }

    QString errorMessage;
    PrivateRepository repository(m_privateDatabase);
    if (!repository.addLoveMakingRecord(
            m_dateTime->dateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), rating,
            m_comment->toPlainText(), &errorMessage))
    {
        QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "提示"),
                             QCoreApplication::translate("Darkeye", "提交失败\n%1").arg(errorMessage));
        return;
    }

    QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"),
                             QCoreApplication::translate("Darkeye", "成功提交一次做爱记录"));
    emit recordAdded();
    accept();
}

} // namespace darkeye
