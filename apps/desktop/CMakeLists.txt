qt_add_library(darkeye_desktop_ui STATIC
    Application.cpp
    Application.h
    ExternalServiceStatus.cpp
    ExternalServiceStatus.h
    MainWindow.cpp
    MainWindow.h
    McpMergeGrant.h
    McpTagController.cpp
    McpTagController.h
    McpTagMergeDialog.cpp
    McpTagMergeDialog.h
    CaptureCoordinator.cpp
    CaptureCoordinator.h
    WorkspaceContext.cpp
    WorkspaceContext.h
    WorkspaceSelection.cpp
    WorkspaceSelection.h
    DataChangeNotifier.cpp
    DataChangeNotifier.h
    WorkspaceController.cpp
    WorkspaceController.h
    WorkspaceCommands.h
    PageRegistry.cpp
    PageRegistry.h
    PageRoutes.h
    PeopleSeedDownload.cpp
    PeopleSeedDownload.h
)
add_library(darkeye::desktop_ui ALIAS darkeye_desktop_ui)
target_include_directories(darkeye_desktop_ui PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
)
target_link_libraries(darkeye_desktop_ui PUBLIC
    darkeye::darkeye_ui
    darkeye::domain
    darkeye::graph
    darkeye::infra
    darkeye::database
    darkeye::services
    darkeye::ui
    PRIVATE
    darkeye::bridge
    darkeye::mcp
    darkeye::dvd_scene
    darkeye::graph_view
    darkeye::resources
    darkeye::cover_maker
    darkeye::docking
    Qt6::CorePrivate
    Qt6::Network
)
if(WIN32)
    target_link_libraries(darkeye_desktop_ui PRIVATE dwmapi)
elseif(APPLE)
    find_library(DARKEYE_APPKIT AppKit REQUIRED)
    target_sources(darkeye_desktop_ui PRIVATE
        MacWindowAppearance.mm MacWindowAppearance.h
        MacWorkspaceShortcuts.mm MacWorkspaceShortcuts.h
    )
    target_link_libraries(darkeye_desktop_ui PRIVATE "${DARKEYE_APPKIT}")
endif()
darkeye_apply_compiler_options(darkeye_desktop_ui)

qt_add_executable(Darkeye WIN32
    main.cpp
)
if(APPLE)
    set(app_icon "${PROJECT_SOURCE_DIR}/resources/logo.icns")
    set_source_files_properties("${app_icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(Darkeye PRIVATE "${app_icon}")
    set_target_properties(Darkeye PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_ICON_FILE "logo.icns"
        MACOSX_BUNDLE_GUI_IDENTIFIER "win.darkeye.desktop"
        MACOSX_BUNDLE_BUNDLE_NAME "Darkeye"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
endif()
if(WIN32)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/resources/logo.rc" PROPERTIES
        OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/resources/logo.ico")
    target_sources(Darkeye PRIVATE "${PROJECT_SOURCE_DIR}/resources/logo.rc")
endif()
target_link_libraries(Darkeye PRIVATE darkeye::desktop_ui)
darkeye_apply_compiler_options(Darkeye)
darkeye_configure_packaging(Darkeye)

qt_add_translations(darkeye_desktop_ui
    SOURCE_TARGETS
        Darkeye darkeye_desktop_ui darkeye_business_ui darkeye_docking
        darkeye_ui darkeye_graph_view MdEditEditor
    PLURALS_TS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/i18n/darkeye_zh_CN.ts"
    TS_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/i18n/darkeye_zh_TW.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/i18n/darkeye_ja.ts"
        "${CMAKE_CURRENT_SOURCE_DIR}/i18n/darkeye_ko.ts"
    RESOURCE_PREFIX "/i18n"
    MERGE_QT_TRANSLATIONS
    QT_TRANSLATION_CATALOGS qtbase
    LUPDATE_TARGET darkeye_update_translations
    LUPDATE_OPTIONS -locations none -no-obsolete
    LRELEASE_OPTIONS -nounfinished
)
