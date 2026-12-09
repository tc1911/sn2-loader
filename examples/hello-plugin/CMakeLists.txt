include(${CMAKE_SOURCE_DIR}/sdk/cmake/sn2-plugin.cmake)

add_library(hello_plugin SHARED hello.cpp)
sn2_add_plugin(hello_plugin)

set_target_properties(hello_plugin PROPERTIES OUTPUT_NAME "hello")
