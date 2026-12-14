#include "QtTestEntry.h"

#include "database/SchemaManager.h"
#include "database/DataChangeSet.h"
#include "database/repositories/PrivateRepository.h"
#include "database/SqliteConnection.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "ui/pages/PersonalRecordManagementWidget.h"
#include "ui/components/ModelSearchBar.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSqlTableModel>
#include <QTableView>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

class PersonalRecordManagementWidgetTest final : public QObject
{
    Q_OBJECT

private slots:
    void editsSearchesAndSavesPrivateRecords();
    void manualSubmitBoundaries();
    void searchNavigatesWithoutFiltering();
};

void PersonalRecordManagementWidgetTest::editsSearchesAndSavesPrivateRecords()
{
    QTemporaryDir temporaryDirectory;
    QVERIFY(temporaryDirectory.isValid());
    darkeye::SqliteConnection connection;
    QString errorMessage;
    QVERIFY2(connection.open(temporaryDirectory.filePath(QStringLiteral("private.db")), false,
                             &errorMessage),
             qPrintable(errorMessage));
    QVERIFY2(darkeye::SchemaManager::initializeEmptyDatabase(
                 connection, darkeye::DatabaseKind::Private, &errorMessage),
             qPrintable(errorMessage));

    auto *application = qobject_cast<QApplication *>(QCoreApplication::instance());
    QVERIFY(application != nullptr);
    darkeye::ThemeService themes(*application);
    darkeye::PersonalRecordManagementWidget widget(connection.database(), themes);
    QVERIFY(!widget.findChild<QSqlTableModel *>());
    widget.show();
    QVERIFY(widget.isInitialized());

    auto *tableChoice = widget.findChild<QComboBox *>(QStringLiteral("DesignComboBox"));
    auto *search = widget.findChild<QLineEdit *>(QStringLiteral("DesignInput"));
    auto *table = widget.findChild<QTableView *>(QStringLiteral("personalRecordTable"));
    auto *model = widget.findChild<QSqlTableModel *>();
    QVERIFY(tableChoice != nullptr);
    QVERIFY(search != nullptr);
    QVERIFY(table != nullptr);
    QVERIFY(model != nullptr);
    QCOMPARE(tableChoice->count(), 3);
    QCOMPARE(tableChoice->itemText(0), QStringLiteral("love_making"));
    QCOMPARE(tableChoice->itemText(1), QStringLiteral("masturbation"));
    QCOMPARE(tableChoice->itemText(2), QStringLiteral("sexual_arousal"));
    QCOMPARE(model->tableName(), QStringLiteral("love_making"));

    const int row = model->rowCount();
    QVERIFY(model->insertRow(row));
    QVERIFY(model->setData(model->index(row, model->record().indexOf(QStringLiteral("event_time"))),
                            QStringLiteral("2026-10-01 12:00")));
    QVERIFY(model->setData(model->index(row, model->record().indexOf(QStringLiteral("rating"))), 4));
    QPushButton *saveButton = nullptr;
    for (QPushButton *button : widget.findChildren<QPushButton *>())
        if (button->accessibleName() == QStringLiteral("保存修改"))
            saveButton = button;
    QVERIFY(saveButton != nullptr);
    saveButton->click();

    QSqlQuery query(connection.database());
    QVERIFY(query.exec(QStringLiteral("SELECT event_time, rating FROM love_making")));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toString(), QStringLiteral("2026-10-01 12:00"));
    QCOMPARE(query.value(1).toInt(), 4);

    const auto rating = model->index(0, model->record().indexOf(QStringLiteral("rating")));
    QVERIFY(model->setData(rating, 5));
    QTimer::singleShot(0, &widget, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Cancel)->click();
    });
    tableChoice->setCurrentIndex(1);
    QCOMPARE(tableChoice->currentIndex(), 0);
    QCOMPARE(model->tableName(), QStringLiteral("love_making"));
    QCOMPARE(model->data(rating).toInt(), 5);
    QTimer::singleShot(0, &widget, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Discard)->click();
    });
    tableChoice->setCurrentIndex(1);
    QCOMPARE(model->tableName(), QStringLiteral("masturbation"));
    tableChoice->setCurrentIndex(0);
    QCOMPARE(model->data(model->index(0, rating.column())).toInt(), 4);

    const QString primary = QStringLiteral("#a13a59");
    QVERIFY(themes.setTheme(darkeye::ThemeId::Light, primary));
    table->selectRow(0);
    table->ensurePolished();
    const QColor highlight(themes.currentTokens().primary);
    QCOMPARE(table->palette().color(QPalette::Active, QPalette::Highlight), highlight);
    QCOMPARE(table->palette().color(QPalette::Inactive, QPalette::Highlight), highlight);

    search->setText(QStringLiteral("不存在"));
    QCOMPARE(table->model()->rowCount(), 1);
    auto *result = widget.findChild<QLabel *>(QStringLiteral("DesignLabel"));
    const auto labels = widget.findChildren<QLabel *>();
    for (auto *label : labels)
        if (label->text() == QStringLiteral("无匹配结果")) result = label;
    QVERIFY(result != nullptr);
    QCOMPARE(result->text(), QStringLiteral("无匹配结果"));
    search->clear();
    QTRY_COMPARE(table->model()->rowCount(), 1);
}

void PersonalRecordManagementWidgetTest::manualSubmitBoundaries()
{
    using namespace darkeye;
    QTemporaryDir dir;
    SqliteConnection db;
    QVERIFY(db.open(dir.filePath("private.db"), false));
    QVERIFY(SchemaManager::initializeEmptyDatabase(db, DatabaseKind::Private));
    QSqlQuery query(db.database());
    QVERIFY(query.exec("INSERT INTO love_making(event_time,rating) VALUES('2026-01-01',1),('2026-01-02',2)"));
    QVERIFY(query.exec("CREATE TRIGGER reject_rating BEFORE UPDATE ON love_making "
                       "WHEN NEW.rating=5 BEGIN SELECT RAISE(ABORT,'reject'); END"));
    QSqlTableModel model(nullptr, db.database());
    model.setTable("love_making");
    model.setEditStrategy(QSqlTableModel::OnManualSubmit);
    model.setSort(model.fieldIndex("event_time"), Qt::AscendingOrder);
    QVERIFY(model.select());
    const auto rating = model.fieldIndex("rating");
    QSignalSpy commits(&DatabaseChanges::instance(), &DatabaseChanges::committed);
    QVERIFY(PrivateRepository::submitPersonalRecords(model));
    QCOMPARE(commits.size(), 0);
    QVERIFY(model.setData(model.index(0, rating), 5));
    QVERIFY(!PrivateRepository::submitPersonalRecords(model));
    QCOMPARE(commits.size(), 0);
    model.revertAll();
    QVERIFY(model.setData(model.index(0, rating), 3));
    QVERIFY(model.setData(model.index(1, rating), 5));
    QVERIFY(!PrivateRepository::submitPersonalRecords(model));
    QVERIFY(model.isDirty(model.index(1, rating)));
    QCOMPARE(commits.size(), 1);
    QCOMPARE(commits.first()[0].toString(), DatabaseChanges::identity(db.database()));
    QCOMPARE(commits.first()[1].value<DataChangeSet>().flags, WorkspaceChanges(PersonalRecordsChanged));
    QVERIFY(query.exec("SELECT rating FROM love_making ORDER BY event_time"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 3);
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), 2);
    query.finish();
    QVERIFY(model.setData(model.index(1, rating), 4));
    QVERIFY(PrivateRepository::submitPersonalRecords(model));
    QCOMPARE(commits.size(), 2);
    QCOMPARE(model.data(model.index(1, rating)).toInt(), 4);
}

void PersonalRecordManagementWidgetTest::searchNavigatesWithoutFiltering()
{
    darkeye::ThemeService themes(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    QStandardItemModel model(3, 1);
    model.setData(model.index(0, 0), QStringLiteral("Match A"));
    model.setData(model.index(1, 0), QStringLiteral("other"));
    model.setData(model.index(2, 0), QStringLiteral("Match B"));
    QTableView table;
    table.setModel(&model);
    darkeye::ModelSearchBar bar(&table, themes);
    auto *input = bar.input();
    auto *result = bar.findChild<QLabel *>();
    QCOMPARE(input->objectName(), QStringLiteral("DesignInput"));
    QCOMPARE(input->width(), 200);
    input->setText(QStringLiteral("match"));
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QCOMPARE(table.selectionModel()->selectedRows().first().row(), 0);
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(result->text(), QStringLiteral("结果 2/2"));
    QCOMPARE(table.selectionModel()->selectedRows().first().row(), 2);
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(result->text(), QStringLiteral("结果 1/2"));
    QTest::keyClick(input, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(result->text(), QStringLiteral("结果 2/2"));
    QCOMPARE(model.rowCount(), 3);
    QVERIFY(!table.isRowHidden(1));
    model.removeRow(2);
    QCOMPARE(result->text(), QStringLiteral("结果 1/1"));
    input->clear();
    QCOMPARE(result->text(), QStringLiteral("无搜索结果"));
    for (auto *button : bar.findChildren<QPushButton *>())
        QVERIFY(!button->isEnabled());
}

DARKEYE_TEST_MAIN(PersonalRecordManagementWidgetTest, QApplication)
#include "PersonalRecordManagementWidgetTest.moc"
