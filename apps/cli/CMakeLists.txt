qt_add_library(darkeye_cli_merge STATIC TagMergeController.cpp TagMergeController.h MergeArguments.h)
target_include_directories(darkeye_cli_merge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(darkeye_cli_merge PUBLIC darkeye::database darkeye::infra Qt6::Core)
if(WIN32)
    target_link_libraries(darkeye_cli_merge PRIVATE Advapi32)
endif()
darkeye_apply_compiler_options(darkeye_cli_merge)

qt_add_executable(darkeye-cli
    main.cpp CollectionCommands.cpp CollectionCommands.h Classification.cpp Classification.h CommandCatalog.cpp CommandCatalog.h MergeCommand.cpp MergeCommand.h
)
target_compile_definitions(darkeye-cli PRIVATE DARKEYE_CLI_VERSION="${PROJECT_VERSION}")
qt_add_resources(darkeye-cli "cli_guide"
    PREFIX "/cli"
    BASE "${PROJECT_SOURCE_DIR}/docs"
    FILES "${PROJECT_SOURCE_DIR}/docs/cli.md"
)
set_target_properties(darkeye-cli PROPERTIES
    WIN32_EXECUTABLE FALSE
    MACOSX_BUNDLE FALSE
)
if(APPLE)
    set_target_properties(darkeye-cli PROPERTIES
        BUILD_RPATH "@executable_path/../Frameworks"
        INSTALL_RPATH "@executable_path/../Frameworks"
    )
endif()
target_link_libraries(darkeye-cli PRIVATE darkeye_cli_merge)
darkeye_apply_compiler_options(darkeye-cli)
darkeye_configure_cli_helper(darkeye-cli Darkeye)
