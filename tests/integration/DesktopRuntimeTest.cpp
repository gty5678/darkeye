#include "DataChangeNotifier.h"

#include <QtTest>

using namespace darkeye;

class DesktopRuntimeTest final : public QObject
{
    Q_OBJECT
private slots:
    void coalescesChangesAndDropsClosedSubscribers()
    {
        DataChangeNotifier changes;
        QSignalSpy applied(&changes, &DataChangeNotifier::pagesUpdated);
        QObject closing;
        int calls = 0;
        connect(&changes, &DataChangeNotifier::changed, &closing, [&] { ++calls; });
        changes.publish(WorksChanged, 11);
        changes.publish(WorksChanged, 11);
        changes.publish(WorksChanged, 12);
        changes.unsubscribe(&closing);
        QCOMPARE(applied.size(), 0);
        QTRY_COMPARE(applied.size(), 1);
        QCOMPARE(calls, 0);
        const auto batch = applied.takeFirst().first().value<DataChangeSet>();
        QCOMPARE(batch.workIds, (QSet<qint64>{11, 12}));
        QVERIFY(!batch.fullGraph());

        changes.publish(WorksChanged, 13);
        changes.publish(WorksChanged);
        changes.publish(WorksChanged, 14);
        changes.publish(TagsChanged);
        QTRY_COMPARE(applied.size(), 1);
        const auto all = applied.takeFirst().first().value<DataChangeSet>();
        QVERIFY(all.allWorks && all.fullGraph() && all.has(TagsChanged));
        QVERIFY(all.workIds.isEmpty());
    }

    void changesDuringDeliveryStartAnotherBatch()
    {
        DataChangeNotifier changes;
        QSignalSpy applied(&changes, &DataChangeNotifier::pagesUpdated);
        connect(&changes, &DataChangeNotifier::changed, this, [&](const DataChangeSet &batch) {
            if (batch.has(WorksChanged)) changes.publish(ActressFavoritesChanged);
        });
        changes.publish(WorksChanged, 42);
        QTRY_COMPARE(applied.size(), 2);
        QCOMPARE(applied.first().first().value<DataChangeSet>().workIds, QSet<qint64>{42});
        QVERIFY(applied.last().first().value<DataChangeSet>().fullGraph());
    }
};

QTEST_GUILESS_MAIN(DesktopRuntimeTest)
#include "DesktopRuntimeTest.moc"
