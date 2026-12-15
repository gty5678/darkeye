#pragma once

#include "WorkspaceSelection.h"

#include <QHash>
#include <QObject>
#include <QPointer>

namespace darkeye
{
namespace myads { class WorkspaceWidget; }
class DataChangeNotifier;
class PageRegistry;

// Only follow sources that can drive the panel. Independent detail tabs
// keep their own selection when the DVD focus moves.
class WorkspaceContext final : public QObject
{
    Q_OBJECT
public:
    WorkspaceContext(myads::WorkspaceWidget *workspace, PageRegistry *registry,
                     DataChangeNotifier &changes, QObject *parent);
    void detach(QWidget *page);
    void registerConsumer(QWidget *page, const SelectionConsumer &consumer);
    void registerSource(QWidget *page, const SelectionProvider &provider);
    void selectionChanged(QWidget *source, SelectionChannel channel = SelectionChannel::Both);

signals:
    void openDvdRequested(qint64 workId, bool expand);

private:
    QHash<QWidget *, SelectionProvider> m_sources;
    struct ChannelState {
        QPointer<QWidget> source;
        WorkspaceSelection::Kind kind = WorkspaceSelection::Kind::Work;
        quint64 revision = 0;
    };
    ChannelState m_graph;
    ChannelState m_timeline;
    QHash<QWidget *, SelectionConsumer> m_consumers;
    void updateLocalGraphFocus();
    void updateTimelineFocus();
    bool hasConsumer(SelectionChannel channel) const;
    void dispatch(SelectionChannel channel, const DataChangeSet *batch = nullptr,
                  QWidget *only = nullptr);

    myads::WorkspaceWidget *m_workspace;
    bool m_openingWorkFromGraph = false;
};

} // namespace darkeye
