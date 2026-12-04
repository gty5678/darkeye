#include "ui/pages/WorkPage.h"

#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/LazyScrollArea.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "database/SqliteConnection.h"
#include "ui/components/WorkCard.h"
#include "ui/components/WorkFilter.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPromise>
#include <QThreadPool>
#include <QVBoxLayout>

namespace darkeye
{
WorkPage::WorkPage(QSqlDatabase database, ThemeService &themeService,
                   QString coverDirectory, QSqlDatabase privateDatabase,
                   QWidget *parent, WorkFilter *filter, std::optional<WorkQuery> savedQuery)
    : LazyWidget(parent), m_themeService(themeService), m_database(database),
      m_queries(std::move(database)),
      m_coverDirectory(std::move(coverDirectory)),
      m_savedQuery(std::move(savedQuery)),
      m_savedQueryContext{privateDatabase.databaseName(), m_coverDirectory},
      m_filter(m_savedQuery ? nullptr : filter)
{
    if (!m_savedQuery && !m_filter)
        m_filter = new WorkFilter(m_database, std::move(privateDatabase), themeService, this, {}, m_coverDirectory);
}

WorkPage::~WorkPage()
{
    if (m_pageQuery) m_pageQuery->cancel();
}

void WorkPage::lazyLoad()
{
    if (m_filter) m_filter->initialize();
    m_largeCoverView = settings::app().workLargeCoverView;
    buildUi();
    if (m_filter)
        connect(m_filter, &WorkFilter::changed, this, [this] { m_lazyArea->reset(); });
    m_lazyArea->setViewportItemHandler([](QWidget *widget, bool active) {
        static_cast<WorkCard *>(widget)->setCoverActive(active);
    });
    m_lazyArea->setAsyncLoader([this](quint64 request, int pageIndex, int pageSize) {
        loadCardPage(request, pageIndex, pageSize);
    });
}

void WorkPage::buildUi()
{
    setObjectName(QStringLiteral("WorkPage"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    if (m_filter && m_filter->parentWidget() == this) m_filter->hide();

    auto *body = new QWidget(this);
    auto *overlay = new QGridLayout(body);
    overlay->setContentsMargins(0, 0, 0, 0);
    m_lazyArea = new LazyScrollArea(m_largeCoverView ? 250 : 220, body);
    m_lazyArea->setPageSize(70);
    m_lazyArea->setUniformRows(m_largeCoverView);
    overlay->addWidget(m_lazyArea, 0, 0);

    m_viewButton = new IconButton(m_largeCoverView ? QStringLiteral("layout_waterfall")
                                                  : QStringLiteral("layout_grid"),
                                  &m_themeService, body);
    m_viewButton->setProperty("workControlId", QStringLiteral("WorkCoverViewButton"));
    m_viewButton->setObjectName(QStringLiteral("WorkCoverViewToggle"));
    m_viewButton->setIconPixelSize(22);
    m_viewButton->setButtonPixelSize(34);
    m_viewButton->setToolTip(m_largeCoverView ? QCoreApplication::translate("Darkeye", "切换为瀑布流")
                                              : QCoreApplication::translate("Darkeye", "切换为普通布局"));
    m_viewButton->setAccessibleName(m_viewButton->toolTip());
    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->setContentsMargins(0, 8, 20, 0);
    buttonLayout->addStretch();
    if (m_savedQuery) {
        auto *refreshButton = new IconButton(QStringLiteral("refresh_cw"), &m_themeService, body);
        refreshButton->setIconPixelSize(22);
        refreshButton->setButtonPixelSize(34);
        refreshButton->setToolTip(QCoreApplication::translate("Darkeye", "刷新作品"));
        refreshButton->setAccessibleName(refreshButton->toolTip());
        buttonLayout->addWidget(refreshButton, 0, Qt::AlignTop);
        connect(refreshButton, &QPushButton::clicked, this, &WorkPage::refresh);
    }
    buttonLayout->addWidget(m_viewButton, 0, Qt::AlignTop);
    overlay->addLayout(buttonLayout, 0, 0, Qt::AlignTop);
    root->addWidget(body, 1);
    connect(m_viewButton, &QPushButton::clicked, this, &WorkPage::toggleCoverSize);
}

void WorkPage::toggleCoverSize()
{
    m_largeCoverView = !m_largeCoverView;
    m_lazyArea->setColumnWidth(m_largeCoverView ? 250 : 220);
    m_lazyArea->setUniformRows(m_largeCoverView);
    m_viewButton->setIconName(m_largeCoverView ? QStringLiteral("layout_waterfall")
                                               : QStringLiteral("layout_grid"));
    m_viewButton->setToolTip(m_largeCoverView ? QCoreApplication::translate("Darkeye", "切换为瀑布流")
                                              : QCoreApplication::translate("Darkeye", "切换为普通布局"));
    m_viewButton->setAccessibleName(m_viewButton->toolTip());
    AppSettings appSettings = settings::app();
    appSettings.workLargeCoverView = m_largeCoverView;
    settings::saveApp(appSettings);
    refresh();
}

void WorkPage::refresh()
{
    const bool initialized = isInitialized();
    initialize();
    if (initialized && (!m_filter || !m_filter->flush())) refreshData();
}

void WorkPage::refreshData()
{
    m_lazyArea->reset(LazyScrollArea::ScrollPosition::Preserve);
}

QSet<qint64> WorkPage::filteredWorkIds()
{
    if (!m_appliedSearch) return {};
    if (!m_filteredWorkIds) m_filteredWorkIds = m_queries.matchingIds(*m_appliedSearch);
    return m_filteredWorkIds.value_or(QSet<qint64>{});
}

QList<WorkSummary> WorkPage::filteredWorks() const
{
    if (!m_appliedSearch) return {};
    return m_queries.all(*m_appliedSearch);
}

void WorkPage::focusSearch()
{
    initialize();
    if (m_filter) m_filter->focusNotes();
}

QWidget *WorkPage::captureContent()
{
    initialize();
    if (m_lazyArea == nullptr)
        return nullptr;
    return m_lazyArea->widget();
}

void WorkPage::refreshFromWorkspace(bool tagsChanged, bool referencesChanged)
{
    initialize();
    if (m_filter && m_filter->parentWidget() == this)
        m_filter->refreshOptions(tagsChanged, referencesChanged);
    refreshData();
}

void WorkPage::loadCardPage(quint64 request, int pageIndex, int pageSize)
{
    struct PageResult
    {
        QList<WorkSummary> works;
        WorkSearch search;
        std::optional<int> total;
        QString error;
    };

    std::optional<WorkQuery> filters;
    if (pageIndex == 0)
        filters = m_savedQuery ? m_savedQuery : std::optional{m_filter->searchRequest()};
    const WorkQueryContext queryContext = m_filter ? m_filter->queryContext() : m_savedQueryContext;
    const WorkSearch appliedSearch = m_appliedSearch.value_or(WorkSearch{});
    const QString databasePath = m_database.databaseName();
    if (m_pageQuery) m_pageQuery->cancel();

    auto *watcher = new QFutureWatcher<PageResult>(this);
    m_pageQuery = watcher;
    connect(watcher, &QFutureWatcher<PageResult>::finished, this,
            [this, watcher, request, pageSize] {
        if (m_pageQuery == watcher) m_pageQuery = nullptr;
        watcher->deleteLater();
        if (!m_lazyArea->isCurrentRequest(request)) return;

        PageResult result = watcher->result();
        if (!result.error.isEmpty()) {
            m_lazyArea->failPage(request);
            ToastNotification::showMessage(
                window(), QCoreApplication::translate("Darkeye", "加载作品失败：%1").arg(result.error),
                ToastNotification::Level::Error, 4000, &m_themeService);
            return;
        }

        if (result.total) {
            if (m_filter) m_filter->updateCount(*result.total);
            m_appliedSearch = std::move(result.search);
            m_filteredWorkIds.reset();
        }
        const int count = static_cast<int>(result.works.size());
        m_lazyArea->completePage(request, count, count == pageSize,
                                 [this, works = std::move(result.works)](int index) {
            auto *card = new WorkCard(works.at(index), m_coverDirectory, m_largeCoverView,
                                      nullptr, true);
            connect(card, &WorkCard::activated, this, &WorkPage::detailRequested);
            connect(card, &WorkCard::editRequested, this, &WorkPage::editRequested);
            return card;
        });
        if (result.total) emit filteredWorksChanged();
    });

    QPromise<PageResult> promise;
    promise.start();
    watcher->setFuture(promise.future());
    QThreadPool::globalInstance()->start(
        [promise = std::move(promise), databasePath, filters, queryContext, appliedSearch, pageIndex, pageSize]() mutable {
        if (promise.isCanceled()) return;

        PageResult result;
        SqliteConnection connection;
        if (connection.open(databasePath, true, &result.error)) {
            const WorkQueryService queries(connection.database());
            auto resolved = filters ? queries.resolve(*filters, queryContext, result.error)
                                    : std::optional{appliedSearch};
            if (promise.isCanceled()) return;
            if (resolved) {
                result.search = std::move(*resolved);
                if (filters) {
                    result.total = queries.count(result.search, &result.error);
                    if (!result.total && result.error.isEmpty())
                        result.error = QCoreApplication::translate("Darkeye", "无法统计作品总数");
                }
                if (promise.isCanceled()) return;
                if (result.error.isEmpty())
                    result.works = queries.page(result.search, pageSize, pageIndex * pageSize, &result.error);
            }
        } else if (result.error.isEmpty()) {
            result.error = QCoreApplication::translate("Darkeye", "无法打开只读数据库");
        }
        promise.addResult(std::move(result));
        promise.finish();
    });
}

} // namespace darkeye
