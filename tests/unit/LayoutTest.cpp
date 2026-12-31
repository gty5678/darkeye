#include "QtTestEntry.h"

#include "darkeye_ui/components/LazyScrollArea.h"
#include "darkeye_ui/layouts/FlowLayout.h"
#include "darkeye_ui/layouts/VerticalFlowLayout.h"
#include "darkeye_ui/layouts/VerticalTextLayout.h"
#include "darkeye_ui/layouts/WaterfallLayout.h"

#include <QLabel>
#include <QScrollBar>
#include <QWidget>
#include <QtTest>

class LayoutTest final : public QObject
{
    Q_OBJECT

private slots:
    void flowLayoutWrapsItems();
    void verticalFlowLayoutWrapsItemsToTheLeft();
    void verticalTextLayoutKeepsPythonPunctuationAndRuns();
    void verticalNamesFitFallbackGlyphs();
    void waterfallUsesShortestColumn();
    void waterfallSupportsSeparateVerticalSpacing();
    void lazyAreaLoadsOnePageAtATime();
    void lazyAreaDiscardsOldBatchesAndRetriesFailedPages();
    void lazyAreaReleasesItemsOutsideViewport();
    void lazyAreaCanReplaceAndClearViewportHandler();
    void lazyAreaSupportsHeaderAndPreloadsUntilScrollable();
    void lazyAreaLoadsNextPageWhenScrolledNearBottom();
    void lazyAreaScrollRangeCoversWholeWaterfall();
    void lazyAreaDetachesOldCardsBeforeDeferredDeletion();
};

void LayoutTest::flowLayoutWrapsItems()
{
    QWidget parent;
    auto *layout = new darkeye::FlowLayout(&parent, 0, 10);
    QList<QLabel *> labels;
    for (int index = 0; index < 3; ++index) {
        auto *label = new QLabel(QString::number(index), &parent);
        label->setFixedSize(50, 20);
        labels.append(label);
        layout->addWidget(label);
    }

    layout->setGeometry(QRect(0, 0, 120, 100));
    QCOMPARE(labels.at(0)->geometry(), QRect(0, 0, 50, 20));
    QCOMPARE(labels.at(1)->geometry(), QRect(60, 0, 50, 20));
    QCOMPARE(labels.at(2)->geometry(), QRect(0, 30, 50, 20));
    QCOMPARE(layout->heightForWidth(120), 50);
}

void LayoutTest::verticalFlowLayoutWrapsItemsToTheLeft()
{
    QWidget parent;
    parent.resize(70, 100);
    auto *layout = new darkeye::VerticalFlowLayout(&parent, 0, 10);
    QList<QLabel *> labels;
    for (int index = 0; index < 3; ++index) {
        auto *label = new QLabel(QString::number(index), &parent);
        label->setFixedSize(20, 40);
        labels.append(label);
        layout->addWidget(label);
    }

    layout->setGeometry(QRect(0, 0, 70, 100));
    QCOMPARE(labels.at(0)->geometry(), QRect(49, 0, 20, 40));
    QCOMPARE(labels.at(1)->geometry(), QRect(49, 50, 20, 40));
    QCOMPARE(labels.at(2)->geometry(), QRect(19, 0, 20, 40));
    QCOMPARE(layout->widthForHeight(100), 50);
}

void LayoutTest::verticalTextLayoutKeepsPythonPunctuationAndRuns()
{
    const QFont font(QStringLiteral("Microsoft YaHei"), 14);
    const QFontMetrics metrics(font);
    darkeye::VerticalTextLayout layout(metrics, metrics.height() * 0.05,
                                       metrics.height() * 0.1);
    QCOMPARE(darkeye::VerticalTextLayout::replaceEllipsis(
                 QStringLiteral("你好，《ABP-123》……")),
             QStringLiteral("你好︐︽ABP-123︾︙"));
    const auto runs = darkeye::VerticalTextLayout::splitTextBlocks(
        QStringLiteral("作品ABP-123︾"));
    QCOMPARE(runs.size(), 3);
    QCOMPARE(runs.at(0).text, QStringLiteral("作品"));
    QVERIFY(!runs.at(0).english);
    QCOMPARE(runs.at(1).text, QStringLiteral("ABP-123"));
    QVERIFY(runs.at(1).english);

    const auto blocks = layout.calculateLayout(QStringLiteral("作品ABP-123"),
                                               100, 200);
    QVERIFY(blocks.size() >= 3);
    bool hasRotatedAscii = false;
    for (const auto &block : blocks) {
        if (block.english && block.text == QStringLiteral("ABP-123")) {
            hasRotatedAscii = qFuzzyCompare(block.rotation, 90.0);
        }
    }
    QVERIFY(hasRotatedAscii);
    QVERIFY(layout.calculateSize(QStringLiteral("很多很多很多文字"),
                                 metrics.height() * 2).width()
            > metrics.maxWidth());
}

void LayoutTest::verticalNamesFitFallbackGlyphs()
{
    const QFontMetrics metrics(QFont(QStringLiteral("Menlo"), 14));
    const darkeye::VerticalTextLayout layout(metrics, metrics.height() * 0.05);
    for (const auto &name : {QStringLiteral("神宫寺奈绪"), QStringLiteral("东尼大木")}) {
        const QSize size = layout.calculateSize(name);
        const auto blocks = layout.calculateLayout(name, size.width(), size.height());
        QCOMPARE(blocks.size(), name.size());
        for (const auto &block : blocks) {
            QVERIFY(block.rect.width() >= metrics.horizontalAdvance(block.text));
            QVERIFY(block.rect.left() >= 0 && block.rect.right() <= size.width());
        }
    }
}

void LayoutTest::waterfallUsesShortestColumn()
{
    QWidget parent;
    auto *layout = new darkeye::WaterfallLayout(&parent, 100, 0, 10);
    auto *first = new QLabel(&parent);
    auto *second = new QLabel(&parent);
    auto *third = new QLabel(&parent);
    first->setFixedSize(100, 40);
    second->setFixedSize(100, 60);
    third->setFixedSize(100, 30);
    layout->addWidget(first);
    layout->addWidget(second);
    layout->addWidget(third);

    layout->setGeometry(QRect(0, 0, 210, 200));
    QCOMPARE(first->geometry(), QRect(0, 0, 100, 40));
    QCOMPARE(second->geometry(), QRect(110, 0, 100, 60));
    QCOMPARE(third->geometry(), QRect(0, 50, 100, 30));
    QCOMPARE(layout->heightForWidth(210), 80);

    layout->setUniformRows(true);
    layout->setGeometry(QRect(0, 0, 210, 200));
    QCOMPARE(third->geometry(), QRect(0, 70, 100, 30));
    QCOMPARE(layout->heightForWidth(210), 100);

    layout->setUniformRows(false);
    layout->setGeometry(QRect(0, 0, 210, 200));
    QCOMPARE(third->geometry(), QRect(0, 50, 100, 30));
}

void LayoutTest::waterfallSupportsSeparateVerticalSpacing()
{
    QWidget parent;
    auto *layout = new darkeye::WaterfallLayout(&parent, 100, 0, 6, 16);
    for (int index = 0; index < 3; ++index) {
        auto *card = new QLabel(&parent);
        card->setFixedSize(100, 40);
        layout->addWidget(card);
    }

    for (bool uniformRows : {false, true}) {
        layout->setUniformRows(uniformRows);
        layout->setGeometry(QRect(0, 0, 206, 100));
        QCOMPARE(layout->itemAt(1)->geometry(), QRect(106, 0, 100, 40));
        QCOMPARE(layout->itemAt(2)->geometry(), QRect(0, 56, 100, 40));
        QCOMPARE(layout->heightForWidth(206), 96);
    }
}

void LayoutTest::lazyAreaLoadsOnePageAtATime()
{
    darkeye::LazyScrollArea area(100);
    area.setPageSize(3);
    int calls = 0;
    area.setLoader([&calls](int page, int pageSize) {
        ++calls;
        QList<QWidget *> result;
        const int count = page == 0 ? pageSize : (page == 1 ? 1 : 0);
        for (int index = 0; index < count; ++index) {
            auto *label = new QLabel(QString::number(index));
            label->setFixedSize(100, 20);
            result.append(label);
        }
        return result;
    });

    QCOMPARE(calls, 1);
    QCOMPARE(area.itemCount(), 3);
    QCOMPARE(area.currentPage(), 1);
    QVERIFY(!area.reachedEnd());

    QVERIFY(area.loadNextPage());
    QCOMPARE(calls, 2);
    QCOMPARE(area.itemCount(), 4);
    QCOMPARE(area.currentPage(), 2);
    QVERIFY(area.reachedEnd());
    QVERIFY(!area.loadNextPage());
    QCOMPARE(calls, 2);
}

void LayoutTest::lazyAreaDiscardsOldBatchesAndRetriesFailedPages()
{
    darkeye::LazyScrollArea area(100);
    area.setPageSize(20);
    quint64 request = 0;
    int requestedPage = -1;
    area.setAsyncLoader([&](quint64 id, int page, int) {
        request = id;
        requestedPage = page;
    });
    area.show();
    auto *status = area.findChild<QLabel *>(QStringLiteral("LazyScrollLoadStatus"));
    QVERIFY(status);
    QVERIFY(status->isVisible());
    QVERIFY(area.loading());
    QVERIFY(!area.loadNextPage());

    int oldCardsCreated = 0;
    const quint64 oldRequest = request;
    area.completePage(oldRequest, 20, true, [&](int) {
        ++oldCardsCreated;
        return new QLabel(QStringLiteral("old"));
    });
    QVERIFY(oldCardsCreated > 0 && oldCardsCreated < 20);
    const int initialBatch = oldCardsCreated;

    area.reset();
    QVERIFY(request != oldRequest);
    QCOMPARE(area.itemCount(), 0);
    area.failPage(oldRequest);
    QVERIFY(area.loading());

    area.completePage(request, 20, true, [](int index) {
        return new QLabel(QString::number(index));
    });
    QTRY_COMPARE(area.itemCount(), 20);
    QCOMPARE(oldCardsCreated, initialBatch);
    QVERIFY(!status->isVisible());
    QVERIFY(area.loadNextPage());
    QCOMPARE(requestedPage, 1);
    const quint64 failedRequest = request;
    area.failPage(failedRequest);
    QVERIFY(status->isVisible());
    QVERIFY(status->text().contains(QStringLiteral("href")));
    QVERIFY(!area.loading());
    QCOMPARE(area.itemCount(), 20);

    emit status->linkActivated(QStringLiteral("retry"));
    QVERIFY(request != failedRequest);
    QCOMPARE(requestedPage, 1);
    QVERIFY(area.loading());
    area.completePage(request, 0, false, {});
    QVERIFY(area.reachedEnd());
    QVERIFY(!status->isVisible());
}

void LayoutTest::lazyAreaReleasesItemsOutsideViewport()
{
    QSet<QWidget *> active;
    darkeye::LazyScrollArea area(100);
    area.resize(140, 150);
    area.setPrefetchDistance(0);
    area.setViewportItemHandler([&active](QWidget *widget, bool visible) {
        if (visible) active.insert(widget);
        else active.remove(widget);
    });
    QList<QWidget *> cards;
    area.setLoader([&cards](int, int) {
        for (int index = 0; index < 12; ++index) {
            auto *card = new QLabel(QString::number(index));
            card->setFixedSize(100, 100);
            cards.append(card);
        }
        return cards;
    });
    area.show();
    QTRY_VERIFY(active.contains(cards.first()));
    QVERIFY(!active.contains(cards.last()));

    auto *scroll = area.verticalScrollBar();
    scroll->setValue(scroll->maximum());
    QTRY_VERIFY(active.contains(cards.last()));
    QVERIFY(!active.contains(cards.first()));

    scroll->setValue(0);
    QTRY_VERIFY(active.contains(cards.first()));
    QVERIFY(!active.contains(cards.last()));

    area.hide();
    QTRY_VERIFY(active.isEmpty());
}

void LayoutTest::lazyAreaCanReplaceAndClearViewportHandler()
{
    QSet<QWidget *> firstActive;
    QSet<QWidget *> secondActive;
    darkeye::LazyScrollArea area(100);
    area.resize(140, 150);
    area.setViewportItemHandler([&firstActive](QWidget *widget, bool active) {
        if (active) firstActive.insert(widget);
        else firstActive.remove(widget);
    });
    auto *card = new QLabel;
    card->setFixedSize(100, 100);
    area.setLoader([card](int, int) { return QList<QWidget *>{card}; });
    area.show();
    QTRY_VERIFY(firstActive.contains(card));

    area.setViewportItemHandler([&secondActive](QWidget *widget, bool active) {
        if (active) secondActive.insert(widget);
        else secondActive.remove(widget);
    });
    QVERIFY(firstActive.isEmpty());
    QTRY_VERIFY(secondActive.contains(card));

    area.hide();
    area.setViewportItemHandler({});
    QVERIFY(secondActive.isEmpty());
    QCoreApplication::processEvents();
    area.setLoader({});
    QCOMPARE(area.itemCount(), 0);
}

void LayoutTest::lazyAreaSupportsHeaderAndPreloadsUntilScrollable()
{
    darkeye::LazyScrollArea area(100);
    area.resize(700, 500);
    auto *header = new QLabel(QStringLiteral("概览"));
    header->setFixedSize(200, 30);
    area.setHeaderWidget(header);
    QCOMPARE(area.headerWidget(), header);
    area.setPageSize(2);
    int calls = 0;
    area.setLoader([&calls](int page, int) {
        ++calls;
        QList<QWidget *> result;
        const int count = page == 0 ? 2 : (page == 1 ? 1 : 0);
        for (int index = 0; index < count; ++index) {
            auto *label = new QLabel(QString::number(index));
            label->setFixedSize(100, 20);
            result.append(label);
        }
        return result;
    });
    area.show();
    QTRY_COMPARE_WITH_TIMEOUT(area.itemCount(), 3, 1000);
    QVERIFY(area.reachedEnd());
    QCOMPARE(calls, 2);
    area.setHeaderWidget(nullptr);
    QVERIFY(area.headerWidget() == nullptr);
}

void LayoutTest::lazyAreaLoadsNextPageWhenScrolledNearBottom()
{
    darkeye::LazyScrollArea area(100);
    area.resize(120, 150);
    area.setPageSize(3);
    int calls = 0;
    area.setLoader([&calls](int page, int pageSize) {
        ++calls;
        QList<QWidget *> result;
        const int count = page < 2 ? pageSize : 0;
        for (int index = 0; index < count; ++index) {
            auto *label = new QLabel(QString::number(page * pageSize + index));
            label->setFixedSize(100, 100);
            result.append(label);
        }
        return result;
    });

    area.show();
    QTRY_VERIFY_WITH_TIMEOUT(area.verticalScrollBar()->maximum() > 0, 1000);
    QCOMPARE(area.itemCount(), 3);
    QCOMPARE(calls, 1);

    area.verticalScrollBar()->setValue(area.verticalScrollBar()->maximum());
    QTRY_COMPARE_WITH_TIMEOUT(area.itemCount(), 6, 1000);
    QCOMPARE(calls, 2);
}

void LayoutTest::lazyAreaScrollRangeCoversWholeWaterfall()
{
    darkeye::LazyScrollArea area(100);
    area.resize(450, 150);
    area.setPageSize(70);
    area.setLoader([](int page, int pageSize) {
        QList<QWidget *> result;
        if (page != 0) return result;
        for (int index = 0; index < pageSize; ++index) {
            auto *label = new QLabel(QString::number(index));
            label->setFixedSize(100, 100);
            result.append(label);
        }
        return result;
    });

    area.show();
    const int expectedHeight = 18 * 100 + 17 * 6;
    QTRY_VERIFY_WITH_TIMEOUT(area.verticalScrollBar()->maximum()
                             >= expectedHeight - area.viewport()->height(), 1000);
}

void LayoutTest::lazyAreaDetachesOldCardsBeforeDeferredDeletion()
{
    darkeye::LazyScrollArea area(100);
    area.setPageSize(1);
    QWidget *firstCard = nullptr;
    area.setLoader([&firstCard](int, int) {
        auto *card = new QLabel;
        card->setFixedSize(100, 20);
        if (firstCard == nullptr) firstCard = card;
        return QList<QWidget *>{card};
    });

    QVERIFY(firstCard != nullptr);
    QVERIFY(firstCard->parentWidget() != nullptr);

    area.reset();

    // deleteLater() is intentionally deferred, but an outgoing card must no
    // longer be a visible child while the new page is laid out.
    QVERIFY(firstCard->parentWidget() == nullptr);
}

DARKEYE_TEST_MAIN(LayoutTest, QApplication)
#include "LayoutTest.moc"
