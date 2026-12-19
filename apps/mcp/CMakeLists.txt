qt_add_executable(darkeye-mcp
    main.cpp
    StdioMcpServer.cpp
    StdioMcpServer.h
)
set_target_properties(darkeye-mcp PROPERTIES
    WIN32_EXECUTABLE FALSE
    MACOSX_BUNDLE FALSE
)
target_link_libraries(darkeye-mcp PRIVATE darkeye::mcp)
darkeye_apply_compiler_options(darkeye-mcp)
darkeye_configure_mcp_helper(darkeye-mcp Darkeye)
