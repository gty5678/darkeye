#pragma once

#include "darkeye_ui/base/LazyWidget.h"

#include <QList>
#include <QSqlDatabase>

class QLabel;
class QStackedWidget;
class QTimer;

namespace darkeye
{

class CalendarHeatmap;
class StatsOverviewCards;
class ThemeService;
class TopActressCard;

class LibraryOverviewPage final : public LazyWidget
{
    Q_OBJECT

public:
    LibraryOverviewPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                        ThemeService &themeService, QWidget *parent = nullptr);
    void refresh();

private:
    void lazyLoad() override;

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    ThemeService &m_themeService;
    StatsOverviewCards *m_overview = nullptr;
};

class TopActressesPage final : public LazyWidget
{
    Q_OBJECT

public:
    TopActressesPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                     ThemeService &themeService, QString actressImageDirectory,
                     QWidget *parent = nullptr);
    void refresh();

signals:
    void actressDetailRequested(qint64 actressId);
    void actressEditRequested(qint64 actressId);

private:
    void lazyLoad() override;

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    ThemeService &m_themeService;
    QString m_actressImageDirectory;
    QList<TopActressCard *> m_topActressCards;
};

class RecordHeatmapPage final : public LazyWidget
{
    Q_OBJECT

public:
    RecordHeatmapPage(QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                      ThemeService &themeService, QWidget *parent = nullptr);
    void refresh();
    [[nodiscard]] QString heatmapError() const;
    [[nodiscard]] bool isHeatmapWaiting() const;
    [[nodiscard]] qint64 lastHeatmapQueryMs() const;
    [[nodiscard]] int currentHeatmapYear() const;
    [[nodiscard]] int currentRecordKindIndex() const;

private:
    void lazyLoad() override;
    void changeYear(int year);
    void requestHeatmapLoad();
    void commitHeatmapLoad(quint64 request, int year, int kindIndex);

    QSqlDatabase m_publicDatabase;
    QSqlDatabase m_privateDatabase;
    ThemeService &m_themeService;
    int m_currentYear = 0;
    int m_recordKindIndex = 0;
    bool m_heatmapInitialLoadPending = true;
    bool m_hasCommittedHeatmap = false;
    quint64 m_requestSerial = 0;
    quint64 m_pendingRequest = 0;
    QString m_heatmapError;
    qint64 m_lastQueryMs = 0;
    QTimer *m_waitHintTimer = nullptr;
    QLabel *m_heatmapTitle = nullptr;
    QLabel *m_heatmapStatus = nullptr;
    QStackedWidget *m_heatmapContent = nullptr;
    QLabel *m_heatmapPlaceholder = nullptr;
    CalendarHeatmap *m_heatmap = nullptr;
};

} // namespace darkeye
