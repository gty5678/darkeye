qt_add_executable(darkeye-cli
    main.cpp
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
target_link_libraries(darkeye-cli PRIVATE darkeye::database darkeye::infra Qt6::Core)
darkeye_apply_compiler_options(darkeye-cli)
darkeye_configure_cli_helper(darkeye-cli Darkeye)
