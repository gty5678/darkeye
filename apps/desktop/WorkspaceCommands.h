#pragma once

#include <QCoreApplication>
#include <QStringList>

namespace darkeye
{
inline const auto lockAllActressAvatarsRoute = QStringLiteral("lock_all_actress_avatars");
inline const auto batchCoverUpscaleRoute = QStringLiteral("batch_cover_upscale_before_2019_10");
inline const auto coverEditorRoutePrefix = QStringLiteral("work_cover/");
inline const auto saveWorkspaceCommand = QStringLiteral("save_workspace");
inline const auto loadWorkspaceCommand = QStringLiteral("load_workspace");
inline const auto deleteWorkspaceCommand = QStringLiteral("workspace_delete");
inline const auto savedWorkspaceRoutePrefix = QStringLiteral("saved_workspace/");
inline const auto deleteWorkspaceRoutePrefix = deleteWorkspaceCommand + u'/';
struct WorkspacePreset {
    QString command;
    const char *title;
    const char *navigationTitle;
    QString icon;
    QString resource;
    bool openLeftSidebar = true;
    bool openRightSidebar = true;
};

inline const WorkspacePreset defaultWorkspacePreset{
    QStringLiteral("restore_workspace_preset"),
    QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 默认"),
    QT_TRANSLATE_NOOP("Darkeye", "默认"),
    QStringLiteral("layout_panel_left"),
    QStringLiteral(":/workspace/browsing.json"),
};
inline const WorkspacePreset workspacePresets[]{
    defaultWorkspacePreset,
    {QStringLiteral("restore_pure_browsing_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 纯浏览"),
     QT_TRANSLATE_NOOP("Darkeye", "纯浏览"),
     QStringLiteral("disc_3"),
     QStringLiteral(":/workspace/pure-browsing.json"),
     false,
     false},
    {QStringLiteral("restore_archive_research_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 档案研究工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "档案研究"),
     QStringLiteral("book_open_text"),
     QStringLiteral(":/workspace/archive-research.json"),
     false,
     false},
    {QStringLiteral("restore_relationship_graph_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 关系图工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "关系图"),
     QStringLiteral("network"),
     QStringLiteral(":/workspace/relationship-graph.json"),
     false,
     false},
    {QStringLiteral("restore_data_management_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 数据管理工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "数据管理"),
     QStringLiteral("database"),
     QStringLiteral(":/workspace/data-management.json"),
     false,
     true},
    {QStringLiteral("restore_statistics_workspace_preset"),
     QT_TRANSLATE_NOOP("Darkeye", "恢复预设工作区布局 · 统计工作区"),
     QT_TRANSLATE_NOOP("Darkeye", "统计"),
     QStringLiteral("chart_line"),
     QStringLiteral(":/workspace/statistics.json"),
     false,
     false},
};

inline const QStringList dialogNavigationActions{
    QStringLiteral("add_quick_work"),
    QStringLiteral("add_actress"),
    QStringLiteral("add_actor"),
    QStringLiteral("add_sexual_rousal_record"),
    QStringLiteral("add_makelove_record"),
    QStringLiteral("add_masturbation_record"),
};


} // namespace darkeye
