include(${CMAKE_SOURCE_DIR}/sdk/cmake/sn2-plugin.cmake)

add_library(base_plugin SHARED base.cpp)
sn2_add_plugin(base_plugin)

set_target_properties(base_plugin PROPERTIES OUTPUT_NAME "base")
