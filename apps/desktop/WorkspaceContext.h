#pragma once

#include <QObject>
#include <QPointer>
#include <QSqlDatabase>

namespace darkeye
{
namespace myads { class WorkspaceWidget; }
class ActressWorkTimeline;
class DataChangeNotifier;
class ForceDirectPage;
class PageRegistry;
class ShelfPage;

// Only follow sources that can drive the panel. Independent detail tabs
// keep their own selection when the DVD focus moves.
class WorkspaceContext final : public QObject
{
    Q_OBJECT
public:
    WorkspaceContext(myads::WorkspaceWidget *workspace, PageRegistry *registry,
                     DataChangeNotifier &changes, QSqlDatabase publicDb, QObject *parent);
    void detach(QWidget *page);
    void selectionChanged(QWidget *source);

signals:
    void switchingPersonChanged();
    void openDvdRequested(qint64 workId, bool expand);

private:
    void followShelf(ShelfPage *shelf);
    void updateLocalGraphFocus();
    void updateLocalGraph();
    void updateTimelineFocus();
    void updateTimeline();

    myads::WorkspaceWidget *m_workspace;
    QSqlDatabase m_publicDatabase;
    QPointer<ForceDirectPage> m_localGraphPage;
    QPointer<QWidget> m_localGraphSource;
    bool m_openingWorkFromGraph = false;
    QPointer<ActressWorkTimeline> m_timelinePage;
    QPointer<QWidget> m_timelineSource;
};

} // namespace darkeye
