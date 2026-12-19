# Inspect the configured targets, including private links and public interfaces.
# The list is limited to production modules, excluding Qt-generated helper targets.
function(darkeye_register_architecture_test)
    set(modules
        darkeye_infra darkeye_motion darkeye_domain darkeye_resources darkeye_gui_utils
        darkeye_bridge darkeye_database darkeye_services darkeye_cover_maker
        darkeye_graph darkeye_graph_view darkeye_render3d darkeye_dvd_scene
        darkeye_ui darkeye_docking MdEditEditor darkeye_business_ui darkeye_desktop_ui)
    set(graph "set(modules ${modules})\n")
    foreach(module IN LISTS modules)
        get_target_property(links ${module} LINK_LIBRARIES)
        get_target_property(interface ${module} INTERFACE_LINK_LIBRARIES)
        set(edges "")
        foreach(link IN LISTS links interface)
            string(REGEX REPLACE "^\\$<LINK_ONLY:([^>]+)>$" "\\1" link "${link}")
            if(NOT TARGET "${link}")
                continue()
            endif()
            get_target_property(real "${link}" ALIASED_TARGET)
            if(real)
                set(link "${real}")
            endif()
            if(module MATCHES "^darkeye_graph(_view)?$" AND link MATCHES "^Qt(6)?::Sql")
                message(FATAL_ERROR "Graph must remain independent of Qt SQL")
            endif()
            if(module MATCHES "^darkeye_(database|services)$" AND link MATCHES "^Qt(6)?::Widgets")
                message(FATAL_ERROR "Write boundary cannot link Qt Widgets: ${module}")
            endif()
            if(link IN_LIST modules)
                list(APPEND edges "${link}")
            endif()
        endforeach()
        list(REMOVE_DUPLICATES edges)
        string(APPEND graph "set(deps_${module} ${edges})\n")
    endforeach()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/ModuleGraph.cmake")
    file(WRITE "${output}" "${graph}")
    add_test(NAME darkeye_architecture_tests COMMAND "${CMAKE_COMMAND}"
        "-DGRAPH=${output}" "-DROOT=${PROJECT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckArchitecture.cmake")
endfunction()

darkeye_register_architecture_test()
