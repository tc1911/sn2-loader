cmake_minimum_required(VERSION 3.20)
project(SN2Loader VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

enable_testing()

if(WIN32)
  if(NOT MINGW)
    message(FATAL_ERROR "SN2Loader requires MinGW-w64 (use cmake/mingw-ucrt.cmake).")
  endif()
  add_subdirectory(loader)
  add_subdirectory(examples/base-plugin)
  add_subdirectory(examples/hello-plugin)
endif()

add_subdirectory(tests)
