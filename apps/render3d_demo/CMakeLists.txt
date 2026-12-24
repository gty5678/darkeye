# This directory is also a standalone Qt-only entry point. It does not find
# database, Quick3D, FreeType or msdfgen packages and does not build the app.
cmake_minimum_required(VERSION 3.25)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DarkeyeRender3dDemo LANGUAGES CXX)
    if(APPLE)
        enable_language(OBJCXX)
    endif()
    get_filename_component(DARKEYE_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    include("${DARKEYE_SOURCE_ROOT}/cmake/CompilerOptions.cmake")
    find_package(Qt6 6.12.0 EXACT REQUIRED COMPONENTS Core Gui Widgets GuiPrivate Multimedia ShaderTools)
    qt_standard_project_setup(REQUIRES 6.12.0)
    include(CTest)
    if(BUILD_TESTING)
        find_package(Qt6 6.12.0 EXACT REQUIRED COMPONENTS Test)
    endif()
    add_subdirectory("${DARKEYE_SOURCE_ROOT}/libs/motion" motion)
    add_subdirectory("${DARKEYE_SOURCE_ROOT}/libs/render3d" render3d)
    add_subdirectory("${DARKEYE_SOURCE_ROOT}/libs/dvd_scene" dvd_scene)
endif()

qt_add_executable(darkeye_render3d_demo main.cpp)
get_filename_component(_dvd_demo_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set_target_properties(darkeye_render3d_demo PROPERTIES
    WIN32_EXECUTABLE FALSE RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_libraries(darkeye_render3d_demo PRIVATE darkeye::dvd_scene)
darkeye_apply_compiler_options(darkeye_render3d_demo)

qt_add_executable(darkeye_dvd_scene_demo
    dvd_demo.cpp
    StreamFixture.h
    DvdJsonLoader.h DvdJsonLoader.cpp
)
set_target_properties(darkeye_dvd_scene_demo PROPERTIES
    WIN32_EXECUTABLE FALSE RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
qt_add_resources(darkeye_dvd_scene_demo dvd_lighting_assets
    PREFIX "/dvd_scene_demo" BASE "${_dvd_demo_root}/resources/hdr"
    FILES "${_dvd_demo_root}/resources/hdr/lebombo_1k.hdr"
          "${_dvd_demo_root}/resources/hdr/fireplace_1k.hdr")
target_link_libraries(darkeye_dvd_scene_demo PRIVATE darkeye::dvd_scene)
if(APPLE)
    set(_probe_dir "${_dvd_demo_root}/libs/render3d/src/renderer")
    target_sources(darkeye_render3d PRIVATE "${_probe_dir}/MetalFrameProbe.mm")
    set_property(TARGET darkeye_render3d PROPERTY OBJCXX_STANDARD 20)
    target_compile_definitions(darkeye_render3d PRIVATE DARKEYE_METAL_PROBE)
    target_compile_definitions(darkeye_dvd_scene_demo PRIVATE DARKEYE_METAL_PROBE)
    target_include_directories(darkeye_dvd_scene_demo PRIVATE "${_probe_dir}")
endif()
set(_dvd_build_identity_source "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildIdentity.cpp")
set(_dvd_build_identity_script "${_dvd_demo_root}/cmake/GenerateBuildIdentity.cmake")
# Seed the source so configure succeeds; the custom target below always runs
# the generator before the demo object is compiled, so changing commits or
# working-tree status cannot leave a stale SHA in an incremental build.
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DDARKEYE_SOURCE_ROOT=${_dvd_demo_root}"
            "-DDARKEYE_OUTPUT=${_dvd_build_identity_source}" -P "${_dvd_build_identity_script}")
set_source_files_properties("${_dvd_build_identity_source}" PROPERTIES GENERATED TRUE)
target_include_directories(darkeye_dvd_scene_demo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(darkeye_dvd_scene_demo PRIVATE "${_dvd_build_identity_source}")
add_custom_target(darkeye_dvd_scene_demo_build_identity
    COMMAND "${CMAKE_COMMAND}" "-DDARKEYE_SOURCE_ROOT=${_dvd_demo_root}"
            "-DDARKEYE_OUTPUT=${_dvd_build_identity_source}" -P "${_dvd_build_identity_script}"
    BYPRODUCTS "${_dvd_build_identity_source}"
    COMMENT "Updating darkeye_dvd_scene_demo build identity"
    VERBATIM)
add_dependencies(darkeye_dvd_scene_demo darkeye_dvd_scene_demo_build_identity)
darkeye_apply_compiler_options(darkeye_dvd_scene_demo)

# Acquisition-only fixture shared verbatim with parent 16556280 for same-caliber
# baseline/candidate measurements.
qt_add_executable(darkeye_render3d_fixed_fixture fixed_fixture.cpp)
set_target_properties(darkeye_render3d_fixed_fixture PROPERTIES
    WIN32_EXECUTABLE FALSE RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
qt_add_resources(darkeye_render3d_fixed_fixture fixed_fixture_assets
    PREFIX "/fixed_fixture" BASE "${_dvd_demo_root}/resources/hdr"
    FILES "${_dvd_demo_root}/resources/hdr/lebombo_1k.hdr"
          "${_dvd_demo_root}/resources/hdr/fireplace_1k.hdr")
target_include_directories(darkeye_render3d_fixed_fixture PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(darkeye_render3d_fixed_fixture PRIVATE "${_dvd_build_identity_source}")
target_link_libraries(darkeye_render3d_fixed_fixture PRIVATE darkeye::dvd_scene)
add_dependencies(darkeye_render3d_fixed_fixture darkeye_dvd_scene_demo_build_identity)
darkeye_apply_compiler_options(darkeye_render3d_fixed_fixture)

# Only deploy modules actually imported by this demo; no QML scan or production
# data/install rules. The executable stays console-enabled for diagnostics.
if(WIN32)
    get_target_property(_render3d_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_render3d_qt_bin "${_render3d_qmake}" DIRECTORY)
    unset(_render3d_deploy CACHE)
    find_program(_render3d_deploy windeployqt HINTS "${_render3d_qt_bin}"
        NO_DEFAULT_PATH NO_CACHE REQUIRED)
    foreach(_demo_target IN ITEMS darkeye_render3d_demo darkeye_dvd_scene_demo darkeye_render3d_fixed_fixture)
    add_custom_command(TARGET ${_demo_target} POST_BUILD
        COMMAND "${_render3d_deploy}"
            "$<IF:$<CONFIG:Debug>,--debug,--release>"
            --no-translations --no-compiler-runtime
            "$<TARGET_FILE:${_demo_target}>"
        VERBATIM)
    endforeach()
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND BUILD_TESTING)
    include("${DARKEYE_SOURCE_ROOT}/tests/support/TestTargets.cmake")
    add_subdirectory("${DARKEYE_SOURCE_ROOT}/tests/render3d" render3d_tests)
    add_subdirectory("${DARKEYE_SOURCE_ROOT}/tests/dvd_scene" dvd_scene_tests)
endif()
