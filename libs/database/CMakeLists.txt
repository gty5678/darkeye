file(GLOB_RECURSE DARKEYE_DATABASE_HEADERS CONFIGURE_DEPENDS "include/*.h")
file(GLOB_RECURSE DARKEYE_DATABASE_SOURCES CONFIGURE_DEPENDS "src/*.cpp")

qt_add_library(darkeye_database STATIC
    ${DARKEYE_DATABASE_HEADERS}
    ${DARKEYE_DATABASE_SOURCES}
    "${PROJECT_SOURCE_DIR}/resources/database_sql.qrc"
)
add_library(darkeye::database ALIAS darkeye_database)

set(people_seed_directory "${PROJECT_SOURCE_DIR}/resources/people-seed")
file(GLOB people_seed_sql LIST_DIRECTORIES false CONFIGURE_DEPENDS
    "${people_seed_directory}/Init-people.sql")
if(people_seed_sql)
    file(GLOB people_seed_images LIST_DIRECTORIES false CONFIGURE_DEPENDS
        "${people_seed_directory}/actressimages/seed-*"
        "${people_seed_directory}/actorimages/seed-*")
else()
    # The local seed export is optional. An empty script skips seeding at startup.
    set(people_seed_directory "${CMAKE_CURRENT_BINARY_DIR}/people-seed")
    set(people_seed_sql "${people_seed_directory}/Init-people.sql")
    file(CONFIGURE OUTPUT "${people_seed_sql}" CONTENT "")
endif()
qt_add_resources(darkeye_database "initial_people"
    PREFIX "/initial-people"
    BASE "${people_seed_directory}"
    FILES ${people_seed_sql} ${people_seed_images})

target_include_directories(darkeye_database PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(darkeye_database
    PUBLIC darkeye::infra darkeye::domain Qt6::Sql
    PRIVATE Qt6::CorePrivate Qt6::Gui Qt6::Network
)
if(WIN32)
    target_link_libraries(darkeye_database PRIVATE Advapi32)
elseif(APPLE)
    find_library(DARKEYE_SECURITY_FRAMEWORK Security REQUIRED)
    find_library(DARKEYE_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
    target_link_libraries(darkeye_database PRIVATE
        ${DARKEYE_SECURITY_FRAMEWORK} ${DARKEYE_COREFOUNDATION_FRAMEWORK})
endif()
darkeye_apply_compiler_options(darkeye_database)
