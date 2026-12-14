cmake_minimum_required(VERSION 3.25)
include("${GRAPH}")

function(check_edges module path)
    if(module IN_LIST path)
        message(FATAL_ERROR "Module cycle: ${path};${module}")
    endif()
    list(APPEND path "${module}")
    foreach(link IN LISTS deps_${module})
        if(link STREQUAL "darkeye_desktop_ui" OR
           (link STREQUAL "darkeye_business_ui" AND NOT module STREQUAL "darkeye_desktop_ui"))
            message(FATAL_ERROR "Reverse UI dependency: ${path};${link}")
        endif()
        if(module MATCHES "^darkeye_(ui|docking|render3d|dvd_scene|graph|graph_view)$"
           AND NOT link MATCHES "^darkeye_(ui|docking|render3d|dvd_scene|graph|graph_view)$")
            message(FATAL_ERROR "Reusable component has a business dependency: ${path};${link}")
        endif()
        check_edges("${link}" "${path}")
    endforeach()
endfunction()

foreach(module IN LISTS modules)
    check_edges("${module}" "")
endforeach()

foreach(dir IN ITEMS libs/ui/layouts/myads libs/darkeye_ui libs/graph libs/graph_view libs/dvd_scene libs/render3d)
    file(GLOB_RECURSE sources "${ROOT}/${dir}/*.cpp" "${ROOT}/${dir}/*.h")
    list(FILTER sources EXCLUDE REGEX "/(tests|demos)/")
    foreach(source IN LISTS sources)
        file(STRINGS "${source}" bad REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"]((.*/)?MainWindow\\.h|ui/(pages|dialogs|components)/|database/|services/|domain/|crawler/)")
        if(bad)
            message(FATAL_ERROR "Business include in ${source}: ${bad}")
        endif()
    endforeach()
endforeach()

# Check direct SQL entry points, not SQL words in translations or comments.
# SummaryQueryWidget binds a locale to a read-only resource for QSqlQueryModel.
file(GLOB_RECURSE sources "${ROOT}/libs/ui/*.cpp" "${ROOT}/libs/ui/*.h"
                          "${ROOT}/apps/desktop/*.cpp" "${ROOT}/apps/desktop/*.h")
foreach(source IN LISTS sources)
    file(STRINGS "${source}" bad REGEX "^[ \t]*[^/\" \t].*\\.transaction\\(|^[ \t]*#[ \t]*include[ \t]*[<\"](QtSql/)?QSqlQuery[>\"]|^[ \t]*(const[ \t]+)?QSqlQuery[ \t]+[A-Za-z_]")
    if(source STREQUAL "${ROOT}/libs/ui/pages/SummaryQueryWidget.cpp")
        list(FILTER bad EXCLUDE REGEX "^#include <QSqlQuery>$|^[ \t]*QSqlQuery query\\(m_database\\);$")
    endif()
    if(bad)
        message(FATAL_ERROR "Move direct SQL to a repository or service: ${source}: ${bad}")
    endif()
endforeach()
