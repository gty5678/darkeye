qt_add_library(darkeye_render3d STATIC
    include/render3d/Mesh.h
    include/render3d/RhiSceneWidget.h
    include/render3d/Transform.h
    include/render3d/Scene.h
    include/render3d/Camera.h
    include/render3d/Material.h
    include/render3d/ModelAsset.h
    include/render3d/Raycaster.h
    include/render3d/Animator.h
    include/render3d/GltfLoader.h
    include/render3d/Lighting.h
    src/assets/EnvironmentMap.cpp
    src/renderer/LightingResources.cpp
    src/renderer/LightingResources.h
    src/Mesh.cpp
    src/scene/Transform.cpp
    src/scene/Scene.cpp
    src/scene/Camera.cpp
    src/assets/ModelAsset.cpp
    src/interaction/Raycaster.cpp
    src/animation/Animator.cpp
    src/assets/Cgltf.cpp
    src/assets/GltfLoader.cpp
    src/renderer/Renderer.h
    src/renderer/Renderer.cpp
    src/renderer/RhiSceneWidget.cpp
)
add_library(darkeye::render3d ALIAS darkeye_render3d)
if(APPLE)
    target_sources(darkeye_render3d PRIVATE src/renderer/MetalSceneColor.mm)
    set_property(TARGET darkeye_render3d PROPERTY OBJCXX_STANDARD 20)
    set_source_files_properties(src/renderer/MetalSceneColor.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(darkeye_render3d PRIVATE "-framework Metal")
endif()
target_include_directories(darkeye_render3d PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_include_directories(darkeye_render3d SYSTEM PRIVATE third_party/cgltf)
target_link_libraries(darkeye_render3d
    PUBLIC Qt6::Gui Qt6::Widgets
    PRIVATE Qt6::GuiPrivate)
qt_add_shaders(darkeye_render3d render3d_shaders
    PREFIX "/render3d"
    GLSL "300es,330"
    DEPENDS shaders/object.glsl shaders/lighting.glsl shaders/coverage.glsl
    FILES shaders/unlit.vert shaders/unlit.frag shaders/present.vert shaders/present.frag shaders/copylinear.frag shaders/accumulate.frag
        shaders/shadow.vert shaders/shadow.frag shaders/depthnormal.vert shaders/depthnormal.frag
        shaders/lightingfullscreen.vert shaders/environment.frag shaders/ssao.frag
        shaders/gtao.frag shaders/ao_bilateral.frag)
qt_add_shaders(darkeye_render3d render3d_probe
    PREFIX "/render3d"
    GLSL "300es,330"
    DEPENDS shaders/object.glsl shaders/lighting.glsl shaders/coverage.glsl
    DEFINES LOCAL_PROBE=1
    FILES shaders/unlit.frag OUTPUTS shaders/probe.frag.qsb)
darkeye_apply_compiler_options(darkeye_render3d)

if(MSVC)
    # MSVC's optimizer reports unreachable fallback code in QtCore/qnumeric.h
    # even when Qt headers are compiled with /external:W0.
    set_property(SOURCE src/renderer/LightingResources.cpp src/renderer/Renderer.cpp
        APPEND PROPERTY COMPILE_OPTIONS /wd4702)
endif()
