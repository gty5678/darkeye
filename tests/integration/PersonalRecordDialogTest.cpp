#include "QtTestEntry.h"
#include "TemporaryDatabases.h"

#include "darkeye_ui/components/RatingSelector.h"
#include "ui/dialogs/AddPersonDialog.h"
#include "ui/dialogs/AddMakeLoveDialog.h"
#include "ui/dialogs/AddMasturbationDialog.h"
#include "ui/dialogs/AddSexualArousalDialog.h"

#include <QDate>
#include <QDateTimeEdit>
#include <QLineEdit>
#include <QTextEdit>
#include <QtTest>

class PersonalRecordDialogTest final : public QObject
{
    Q_OBJECT

private slots:
    void mirrorsPythonDialogFieldsAndDefaults();
};

void PersonalRecordDialogTest::mirrorsPythonDialogFieldsAndDefaults()
{
    darkeye::test::TemporaryDatabases databases;
    QString errorMessage;
    QVERIFY2(databases.initialize(&errorMessage), qPrintable(errorMessage));

    darkeye::AddMakeLoveDialog loveMaking(databases.privateConnection.database());
    QCOMPARE(loveMaking.windowTitle(), QStringLiteral("添加做爱记录"));
    QVERIFY(loveMaking.findChild<darkeye::RatingSelector *>(QStringLiteral("ratingInput")));
    auto *loveTime =
        loveMaking.findChild<QDateTimeEdit *>(QStringLiteral("dateTimeInput"));
    QVERIFY(loveTime);
    QCOMPARE(loveTime->displayFormat(), QStringLiteral("yy-MM-dd HH:mm"));
    QVERIFY(loveMaking.findChild<QTextEdit *>(QStringLiteral("commentInput")));

    darkeye::AddMasturbationDialog masturbation(databases.publicConnection.database(),
                                                 databases.privateConnection.database());
    QCOMPARE(masturbation.windowTitle(), QStringLiteral("添加自慰记录"));
    QVERIFY(masturbation.findChild<QLineEdit *>(QStringLiteral("serialNumberInput")));
    QVERIFY(masturbation.findChild<QLineEdit *>(QStringLiteral("toolInput")));
    QVERIFY(masturbation.findChild<darkeye::RatingSelector *>(QStringLiteral("ratingInput")));

    darkeye::AddSexualArousalDialog arousal(databases.privateConnection.database());
    QCOMPARE(arousal.windowTitle(), QStringLiteral("添加无意识性器官唤醒记录"));
    auto *arousalTime = arousal.findChild<QDateTimeEdit *>(QStringLiteral("dateTimeInput"));
    QVERIFY(arousalTime);
    QCOMPARE(arousalTime->date(), QDate::currentDate());
    QCOMPARE(arousalTime->time().hour(), 6);
    QCOMPARE(arousalTime->time().minute(), 0);

    darkeye::AddPersonDialog actor(darkeye::PersonKind::Actor, databases.publicConnection.database());
    QCOMPARE(actor.windowTitle(), QStringLiteral("添加新男优"));
    QVERIFY(actor.findChild<QLineEdit *>(QStringLiteral("ActorChineseNameInput")));
    QVERIFY(actor.findChild<QLineEdit *>(QStringLiteral("ActorJapaneseNameInput")));
    QVERIFY(actor.findChild<QWidget *>(QStringLiteral("ActorJapaneseSearchButton")));

    darkeye::AddPersonDialog actress(darkeye::PersonKind::Actress, databases.publicConnection.database());
    QCOMPARE(actress.windowTitle(), QStringLiteral("添加新女优"));
    QVERIFY(actress.findChild<QLineEdit *>(QStringLiteral("ActressChineseNameInput")));
    QVERIFY(actress.findChild<QLineEdit *>(QStringLiteral("ActressJapaneseNameInput")));
    QVERIFY(actress.findChild<QWidget *>(QStringLiteral("ActressJapaneseSearchButton")));
}

DARKEYE_TEST_MAIN(PersonalRecordDialogTest, QApplication)
#include "PersonalRecordDialogTest.moc"
