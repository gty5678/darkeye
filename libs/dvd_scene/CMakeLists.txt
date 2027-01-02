qt_add_library(darkeye_dvd_scene STATIC
    include/dvd_scene/DvdItemViewModel.h
    include/dvd_scene/DvdShelfController.h
    include/dvd_scene/DvdCaseFactory.h
    include/dvd_scene/CoverTextureCache.h
    include/dvd_scene/DvdInteractionController.h
    include/dvd_scene/DvdSceneWidget.h
    include/dvd_scene/DvdModelAsset.h
    src/DvdShelfController.cpp
    src/DvdCaseFactory.cpp
    src/CoverTextureCache.cpp
    src/ShelfStreamPlanner.cpp
    src/SpineTexture.cpp
    src/DvdInteractionController.cpp
    src/DvdSceneResources.h
    src/DvdSceneResources.cpp
    src/DvdSceneWidget.cpp
)
add_library(darkeye::dvd_scene ALIAS darkeye_dvd_scene)
set(dvd_shelf_model "${CMAKE_CURRENT_SOURCE_DIR}/../dvd/dvd-shelf.glb")
set(dvd_detailed_model "${CMAKE_CURRENT_SOURCE_DIR}/../dvd/dvd-detailed.glb")
set_source_files_properties("${dvd_shelf_model}" PROPERTIES QT_RESOURCE_ALIAS "dvd-shelf.glb")
set_source_files_properties("${dvd_detailed_model}" PROPERTIES QT_RESOURCE_ALIAS "dvd-detailed.glb")
foreach(variant double triple)
    foreach(lod detailed shelf)
        set(filename "dvd-${lod}-${variant}.glb")
        set(path "${CMAKE_CURRENT_SOURCE_DIR}/../dvd/${filename}")
        set_source_files_properties("${path}" PROPERTIES QT_RESOURCE_ALIAS "${filename}")
        list(APPEND dvd_variants "${path}")
    endforeach()
endforeach()
qt_add_resources(darkeye_dvd_scene dvd_scene_defaults
    PREFIX "/dvd_scene" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../../resources"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/maps/0.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-pull.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-open.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-close.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-insert.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-hover-out.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../resources/sounds/dvd-hover-in.wav"
        ${dvd_variants}
        "${dvd_shelf_model}"
        "${dvd_detailed_model}")
target_include_directories(darkeye_dvd_scene PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(darkeye_dvd_scene PUBLIC darkeye::domain darkeye::render3d darkeye::motion PRIVATE Qt6::Multimedia)
darkeye_apply_compiler_options(darkeye_dvd_scene)
