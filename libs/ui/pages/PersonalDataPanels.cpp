#include "ui/pages/PersonalDataPanels.h"
#include "darkeye_ui/theme/Spacing.h"

#include "ui/pages/PageScrollArea.h"

#include "database/SqliteConnection.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/StatisticsRepository.h"
#include "darkeye_ui/components/Charts.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/SoftShadow.h"
#include "ui/components/PersonCard.h"
#include "ui/components/StatsOverviewCards.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QButtonGroup>
#include <QDate>
#include <QElapsedTimer>
#include <QFrame>
#include <QEvent>
#include <QHBoxLayout>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QThreadPool>
#include <QVBoxLayout>

namespace darkeye
{

class OctagonCard : public QWidget
{
public:
    OctagonCard(ThemeService &themeService, const QMargins &margins, QWidget *parent)
        : QWidget(parent), m_themeService(themeService)
    {
        setObjectName(QStringLiteral("PersonalSummaryCard"));
        // Preserve the 170x250 card body and give the shadow its own space.
        setFixedSize(170 + 2 * kShadowMargin, 250 + 2 * kShadowMargin);
        setAttribute(Qt::WA_TranslucentBackground);
        setAutoFillBackground(false);

        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(margins + QMargins(kShadowMargin, kShadowMargin,
                                                       kShadowMargin, kShadowMargin));
        connect(&m_themeService, &ThemeService::themeChanged, this,
                [this] { update(); });
        requestShadow();
    }

public:
    QVBoxLayout *contentLayout() const { return m_layout; }

protected:
    bool event(QEvent *event) override
    {
        const bool handled = QWidget::event(event);
        if (event->type() == QEvent::DevicePixelRatioChange)
            requestShadow();
        return handled;
    }

    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        const ThemeTokens tokens = m_themeService.currentTokens();
        QPainter painter(this);
        if (!m_shadow.isNull()) painter.drawPixmap(0, 0, m_shadow);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(tokens.background));
        painter.drawPath(cardPath());
    }

private:
    QPainterPath cardPath() const
    {
        return chamferPath(QRectF(rect()).adjusted(kShadowMargin, kShadowMargin,
                                                  -kShadowMargin, -kShadowMargin), 20);
    }

    void requestShadow()
    {
        const quint64 request = ++m_shadowRequest;
        const qreal dpr = devicePixelRatioF();
        const QSize pixels(qCeil(width() * dpr), qCeil(height() * dpr));
        const auto path = cardPath();
        QPointer<OctagonCard> guard(this);
        QThreadPool::globalInstance()->start([guard, request, dpr, pixels, path] {
            const QImage image = renderSoftShadow(pixels, path, dpr);
            if (!guard) return;
            QMetaObject::invokeMethod(guard, [guard, request, image] {
                if (!guard || guard->m_shadowRequest != request) return;
                guard->m_shadow = QPixmap::fromImage(image);
                guard->update();
            }, Qt::QueuedConnection);
        });
    }

    static constexpr int kShadowMargin = 8;
    ThemeService &m_themeService;
    QVBoxLayout *m_layout = nullptr;
    QPixmap m_shadow;
    quint64 m_shadowRequest = 0;
};

class TopActressCard final : public OctagonCard
{
    Q_OBJECT

public:
    TopActressCard(std::optional<int> days, QString imageDirectory, ThemeService &themeService,
                   QWidget *parent = nullptr)
        : OctagonCard(themeService, QMargins(10, 0, 10, 10), parent),
          m_days(days)
    {
        const QString titleText = days ? QCoreApplication::translate("Darkeye", "过去%1天最喜欢的女优").arg(*days)
                                       : QCoreApplication::translate("Darkeye", "历史最喜欢的女优");
        auto *title = new DesignLabel(titleText, this);
        title->setAlignment(Qt::AlignCenter);
        m_personCard = new PersonCard(0, QCoreApplication::translate("Darkeye", "加载中..."), {},
                                      imageDirectory, this);
        contentLayout()->addWidget(title, 0, Qt::AlignCenter);
        contentLayout()->addWidget(m_personCard, 0, Qt::AlignCenter);
        connect(m_personCard, &PersonCard::activated, this, [this](qint64 actressId) {
            if (actressId > 0)
                emit actressDetailRequested(actressId);
        });
        connect(m_personCard, &PersonCard::editRequested, this, [this](qint64 actressId) {
            if (actressId > 0)
                emit actressEditRequested(actressId);
        });
    }

    std::optional<int> days() const { return m_days; }

    void setStatistic(const std::optional<TopActressStatistic> &statistic)
    {
        if (!statistic.has_value())
        {
            m_personCard->updateData(0, QCoreApplication::translate("Darkeye", "暂无记录"), {});
            return;
        }
        m_personCard->updateData(statistic->actressId, statistic->name,
                                 statistic->imagePath);
    }

signals:
    void actressDetailRequested(qint64 actressId);
    void actressEditRequested(qint64 actressId);

private:
    std::optional<int> m_days;
    PersonCard *m_personCard = nullptr;
};

namespace
{
QVBoxLayout *createPanelLayout(LazyWidget *page)
{
    auto *content = addPageScrollArea(page);
    content->setObjectName(QStringLiteral("PersonalPanelCanvas"));
    content->setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(Spacing::Page);
    return layout;
}
} // namespace

LibraryOverviewPage::LibraryOverviewPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                         ThemeService &themeService, QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase)), m_themeService(themeService)
{
}

void LibraryOverviewPage::lazyLoad()
{
    auto *root = createPanelLayout(this);
    m_overview = new StatsOverviewCards(m_publicDatabase, m_privateDatabase, m_themeService,
                                       root->parentWidget());
    root->addWidget(m_overview);
    root->addStretch();
}

void LibraryOverviewPage::refresh()
{
    if (isInitialized())
        m_overview->refresh();
}

TopActressesPage::TopActressesPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                 ThemeService &themeService, QString actressImageDirectory,
                                 QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase)), m_themeService(themeService),
      m_actressImageDirectory(std::move(actressImageDirectory))
{
}

void TopActressesPage::lazyLoad()
{
    auto *root = createPanelLayout(this);
    auto *summary = new QHBoxLayout;
    summary->setContentsMargins(0, 0, 0, 0);
    summary->setSpacing(Spacing::ControlGap);
    summary->addStretch();
    const std::optional<int> periods[] = {30, 180, 365, std::nullopt};
    for (const auto days : periods)
    {
        auto *card = new TopActressCard(days, m_actressImageDirectory,
                                        m_themeService, root->parentWidget());
        connect(card, &TopActressCard::actressDetailRequested, this,
                &TopActressesPage::actressDetailRequested);
        connect(card, &TopActressCard::actressEditRequested, this,
                &TopActressesPage::actressEditRequested);
        m_topActressCards.append(card);
        summary->addWidget(card);
    }
    summary->addStretch();
    root->addLayout(summary);

    root->addStretch();
    refresh();
}

void TopActressesPage::refresh()
{
    StatisticsRepository statistics(m_publicDatabase, m_privateDatabase);
    for (auto *card : m_topActressCards)
        card->setStatistic(statistics.topActress(card->days()));
}

RecordHeatmapPage::RecordHeatmapPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                                     ThemeService &themeService, QWidget *parent)
    : LazyWidget(parent), m_publicDatabase(std::move(publicDatabase)),
      m_privateDatabase(std::move(privateDatabase)), m_themeService(themeService)
{
}

void RecordHeatmapPage::lazyLoad()
{
    auto *root = createPanelLayout(this);
    // Keep the heatmap controls inside one centered panel, as in the Python UI:
    // title and record-type arrows on the left, a vertically scrollable year list on the right.
    auto *heatmapPanel = new QWidget(root->parentWidget());
    heatmapPanel->setObjectName(QStringLiteral("PersonalRecordPanel"));
    auto *panelLayout = new QHBoxLayout(heatmapPanel);
    panelLayout->setContentsMargins(0, 0, 0, 0);

    auto *heatmapColumn = new QVBoxLayout;
    auto *heatmapHeader = new QHBoxLayout;
    StatisticsRepository statistics(m_publicDatabase, m_privateDatabase);
    const int currentYear = QDate::currentDate().year();
    const int earliestYear = qMin(currentYear, statistics.earliestRecordYear());
    m_currentYear = currentYear;

    m_heatmapTitle = new DesignLabel(QCoreApplication::translate("Darkeye", "加载中..."), heatmapPanel);
    m_heatmapTitle->setObjectName(QStringLiteral("RecordHeatmapTitle"));
    auto *previousKind = new IconPushButton(QStringLiteral("arrow_up"), &m_themeService,
                                             heatmapPanel);
    previousKind->setObjectName(QStringLiteral("RecordKindPrevious"));
    auto *nextKind = new IconPushButton(QStringLiteral("arrow_down"), &m_themeService,
                                         heatmapPanel);
    nextKind->setObjectName(QStringLiteral("RecordKindNext"));
    m_heatmapStatus = new DesignLabel({}, heatmapPanel);
    m_heatmapStatus->setObjectName(QStringLiteral("RecordHeatmapStatus"));
    static_cast<DesignLabel *>(m_heatmapStatus)->setTone(QStringLiteral("muted"));
    m_heatmapStatus->hide();
    heatmapHeader->addWidget(m_heatmapTitle);
    heatmapHeader->addWidget(previousKind);
    heatmapHeader->addWidget(nextKind);
    heatmapHeader->addWidget(m_heatmapStatus);
    heatmapHeader->addStretch();
    heatmapColumn->addLayout(heatmapHeader);

    m_waitHintTimer = new QTimer(this);
    m_waitHintTimer->setSingleShot(true);
    m_waitHintTimer->setInterval(200);
    connect(m_waitHintTimer, &QTimer::timeout, this, [this] {
        if (m_pendingRequest != 0 && m_pendingRequest == m_requestSerial
            && m_heatmapStatus != nullptr && m_heatmapError.isEmpty()) {
            m_heatmapStatus->setText(QCoreApplication::translate("Darkeye", "加载中..."));
            m_heatmapStatus->show();
        }
    });

    // Match the Python SwitchHeapMap: switch to a stable loading page before
    // replacing a year's cells.  This prevents a transparent-widget repaint
    // from exposing the native black backing store for one frame.
    m_heatmapContent = new QStackedWidget(heatmapPanel);
    m_heatmapContent->setFixedSize(750, 155);
    m_heatmapPlaceholder = new DesignLabel(QCoreApplication::translate("Darkeye", "加载中..."), m_heatmapContent);
    m_heatmapPlaceholder->setObjectName(QStringLiteral("PersonalRecordHeatmapPlaceholder"));
    m_heatmapPlaceholder->setAlignment(Qt::AlignCenter);
    m_heatmapPlaceholder->setFixedSize(750, 155);
    m_heatmap = new CalendarHeatmap(currentYear, {}, &m_themeService, m_heatmapContent);
    const QString interfaceLocale = settings::activeInterfaceLocale();
    m_heatmap->setLocale(interfaceLocale.isEmpty() ? QLocale(QLocale::Chinese, QLocale::China)
                                                   : QLocale(interfaceLocale));
    m_heatmap->setObjectName(QStringLiteral("PersonalRecordHeatmap"));
    m_heatmapContent->addWidget(m_heatmapPlaceholder);
    m_heatmapContent->addWidget(m_heatmap);
    m_heatmapContent->setCurrentWidget(m_heatmapPlaceholder);
    heatmapColumn->addWidget(m_heatmapContent);
    panelLayout->addLayout(heatmapColumn);

    auto *yearList = new QScrollArea(heatmapPanel);
    yearList->setObjectName(QStringLiteral("RecordYearButtonList"));
    yearList->setWidgetResizable(true);
    yearList->setFrameShape(QFrame::NoFrame);
    // Python's ButtonList keeps its 100px buttons plus layout margins and
    // hides the scrollbars instead of shrinking the viewport around them.
    yearList->setFixedSize(118, 200);
    yearList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    yearList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *yearContainer = new QWidget(yearList);
    auto *yearLayout = new QVBoxLayout(yearContainer);
    auto *yearGroup = new QButtonGroup(yearContainer);
    yearGroup->setExclusive(true);
    for (int year = currentYear; year >= earliestYear; --year)
    {
        auto *button = new DesignButton(QString::number(year), yearContainer);
        button->setCheckable(true);
        button->setFixedSize(100, 40);
        button->setChecked(year == currentYear);
        yearGroup->addButton(button, year);
        yearLayout->addWidget(button);
    }
    yearLayout->addStretch();
    yearList->setWidget(yearContainer);
    panelLayout->addWidget(yearList);
    root->addWidget(heatmapPanel, 0, Qt::AlignHCenter);
    root->addStretch();

    connect(previousKind, &QPushButton::clicked, this, [this] {
        m_recordKindIndex = (m_recordKindIndex + 2) % 3;
        refresh();
    });
    connect(nextKind, &QPushButton::clicked, this, [this] {
        m_recordKindIndex = (m_recordKindIndex + 1) % 3;
        refresh();
    });
    connect(yearGroup, &QButtonGroup::idClicked, this, [this](int year) {
        changeYear(year);
    });
    refresh();
}

QString RecordHeatmapPage::heatmapError() const { return m_heatmapError; }
bool RecordHeatmapPage::isHeatmapWaiting() const { return m_pendingRequest != 0; }
qint64 RecordHeatmapPage::lastHeatmapQueryMs() const { return m_lastQueryMs; }
int RecordHeatmapPage::currentHeatmapYear() const { return m_currentYear; }
int RecordHeatmapPage::currentRecordKindIndex() const { return m_recordKindIndex; }

void RecordHeatmapPage::setHeatmapQueryLoaderForTesting(HeatmapQueryLoader loader)
{
    m_heatmapQueryLoader = std::move(loader);
}

void RecordHeatmapPage::refresh()
{
    if (!m_heatmap)
        return;
    requestHeatmapLoad();
}

void RecordHeatmapPage::requestHeatmapLoad()
{
    const quint64 request = ++m_requestSerial;
    m_pendingRequest = request;
    m_heatmapError.clear();
    if (m_heatmapInitialLoadPending)
    {
        // Keep the existing loading placeholder for the very first request.
        m_heatmapInitialLoadPending = false;
        m_hasCommittedHeatmap = false;
        m_heatmapTitle->setText(QCoreApplication::translate("Darkeye", "加载中..."));
        m_heatmapContent->setCurrentWidget(m_heatmapPlaceholder);
    }
    else if (m_heatmapStatus != nullptr)
    {
        // Existing content and its title stay committed while loading.
        m_heatmapStatus->hide();
    }
    if (m_waitHintTimer != nullptr)
    {
        m_waitHintTimer->stop();
        m_waitHintTimer->start();
    }
    const int year = m_currentYear;
    const int kindIndex = m_recordKindIndex;
    QPointer<RecordHeatmapPage> guard(this);
    auto completion = [guard, request, year, kindIndex](
                          QMap<QDate, int> counts, QString error, qint64 elapsedMs) {
        if (!guard)
            return;
        QMetaObject::invokeMethod(guard, [guard, request, year, kindIndex,
                                          counts = std::move(counts),
                                          error = std::move(error), elapsedMs]() mutable {
            if (!guard)
                return;
            guard->commitHeatmapLoad(request, year, kindIndex, counts, error, elapsedMs);
        }, Qt::QueuedConnection);
    };
    if (m_heatmapQueryLoader)
    {
        m_heatmapQueryLoader(year, kindIndex, std::move(completion));
        return;
    }
    // Read-only worker connection: never share the GUI QSqlDatabase handle
    // across threads. Completion is posted back to the page's owning thread.
    const QString databasePath = m_privateDatabase.databaseName();
    QThreadPool::globalInstance()->start(
        [databasePath, year, kindIndex, completion = std::move(completion)]() mutable {
        QElapsedTimer timer;
        timer.start();
        QMap<QDate, int> counts;
        QString error;
        if (!databasePath.isEmpty())
        {
            SqliteConnection connection;
            if (connection.open(databasePath, true, &error))
            {
                PrivateRepository repository(connection.database());
                counts = repository.dailyCounts(
                    year, static_cast<PersonalRecordKind>(kindIndex), &error);
            }
        }
        else
        {
            error = QStringLiteral("private database is not open");
        }
        completion(std::move(counts), std::move(error), timer.elapsed());
    });
}

void RecordHeatmapPage::commitHeatmapLoad(quint64 request, int year, int kindIndex,
                                          const QMap<QDate, int> &counts,
                                          const QString &error, qint64 elapsedMs)
{
    if (request != m_requestSerial || !m_heatmap)
        return;
    m_lastQueryMs = elapsedMs;
    m_pendingRequest = 0;
    if (m_waitHintTimer != nullptr)
        m_waitHintTimer->stop();

    if (!error.isEmpty())
    {
        m_heatmapError = error;
        if (m_heatmapStatus != nullptr)
        {
            m_heatmapStatus->setText(QCoreApplication::translate("Darkeye", "加载失败"));
            m_heatmapStatus->show();
        }
        if (!m_hasCommittedHeatmap)
            m_heatmapTitle->setText(QCoreApplication::translate("Darkeye", "加载失败"));
        return;
    }

    m_heatmapError.clear();
    if (m_heatmapStatus != nullptr)
    {
        m_heatmapStatus->hide();
        m_heatmapStatus->clear();
    }
    QHash<QDate, int> hash;
    for (auto iterator = counts.cbegin(); iterator != counts.cend(); ++iterator)
        hash.insert(iterator.key(), iterator.value());
    int total = 0;
    for (const int count : counts)
        total += count;
    const QStringList names{QCoreApplication::translate("Darkeye", "撸管"),
                            QCoreApplication::translate("Darkeye", "做爱"),
                            QCoreApplication::translate("Darkeye", "晨勃")};
    m_heatmapTitle->setText(QCoreApplication::translate("Darkeye", "%1%2次在当年中")
                                .arg(names.at(kindIndex))
                                .arg(total));
    m_heatmap->updateData(year, hash);
    m_heatmapContent->setCurrentWidget(m_heatmap);
    m_hasCommittedHeatmap = true;
}

void RecordHeatmapPage::changeYear(int year)
{
    if (year == m_currentYear) return;
    m_currentYear = year;
    // Retain the last committed chart and title; the request sequence decides
    // which callback may commit the new year.
    refresh();
}

} // namespace darkeye

#include "PersonalDataPanels.moc"
