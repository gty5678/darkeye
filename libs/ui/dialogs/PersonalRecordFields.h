#pragma once

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/TokenViews.h"

#include <QCoreApplication>
#include <QGridLayout>
#include <QTimeZone>

namespace darkeye
{

struct PersonalRecordFields
{
    explicit PersonalRecordFields(QWidget *parent, const QDateTime &initial = QDateTime::currentDateTime())
        : commentLabel(new DesignLabel(QCoreApplication::translate("Darkeye", "事后评价"), parent)),
          comment(new DesignTextEdit(parent)),
          timeLabel(new DesignLabel(QCoreApplication::translate("Darkeye", "时间"), parent)),
          dateTime(new TokenDateTimeEdit(parent)),
          commit(new DesignButton(QCoreApplication::translate("Darkeye", "提交记录"), parent))
    {
        comment->setObjectName(QStringLiteral("commentInput"));
        dateTime->setObjectName(QStringLiteral("dateTimeInput"));
        dateTime->setDisplayFormat(QStringLiteral("yy-MM-dd HH:mm"));
        dateTime->setDateTime(initial);
        dateTime->setCalendarPopup(true);
        dateTime->setMinimumTime(QTime(0, 0));
        dateTime->setMaximumTime(QTime(23, 59));
        dateTime->setTimeZone(QTimeZone::systemTimeZone());
        commit->setObjectName(QStringLiteral("commitButton"));
    }

    void addTo(QGridLayout *layout, int row) const
    {
        layout->addWidget(timeLabel, row, 0, Qt::AlignRight);
        layout->addWidget(dateTime, row, 1);
        layout->addWidget(commentLabel, row + 1, 0, Qt::AlignRight);
        layout->addWidget(comment, row + 1, 1);
        layout->addWidget(commit, row + 2, 1);
    }

    DesignLabel *commentLabel;
    DesignTextEdit *comment;
    DesignLabel *timeLabel;
    TokenDateTimeEdit *dateTime;
    DesignButton *commit;
};

} // namespace darkeye
