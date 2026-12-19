add_library(darkeye_motion STATIC
    include/motion/Motion.h
    src/Motion.cpp
)
add_library(darkeye::motion ALIAS darkeye_motion)
set_property(TARGET darkeye_motion PROPERTY AUTOMOC ON)
target_include_directories(darkeye_motion PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
)
target_link_libraries(darkeye_motion PUBLIC Qt6::Core)
darkeye_apply_compiler_options(darkeye_motion)
