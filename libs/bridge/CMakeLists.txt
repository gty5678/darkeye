set(DARKEYE_MCP_HEADERS
    include/mcp/LocalMcpClient.h
    include/mcp/LocalMcpHost.h
    include/mcp/McpTools.h
)
set(DARKEYE_MCP_SOURCES
    src/mcp/LocalMcpClient.cpp
    src/mcp/LocalMcpHost.cpp
)

add_library(darkeye_mcp STATIC
    ${DARKEYE_MCP_HEADERS}
    ${DARKEYE_MCP_SOURCES}
)
add_library(darkeye::mcp ALIAS darkeye_mcp)
target_include_directories(darkeye_mcp PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(darkeye_mcp
    PUBLIC Qt6::Core
    PRIVATE Qt6::Network
)
if(WIN32)
    target_link_libraries(darkeye_mcp PRIVATE Advapi32)
endif()
darkeye_apply_compiler_options(darkeye_mcp)

add_library(darkeye_bridge STATIC
    include/http/LocalApiServer.h
    src/LocalApiServer.cpp
)
add_library(darkeye::bridge ALIAS darkeye_bridge)
target_include_directories(darkeye_bridge PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(darkeye_bridge
    PUBLIC Qt6::Core
    PRIVATE Qt6::HttpServer Qt6::Network
)
darkeye_apply_compiler_options(darkeye_bridge)
