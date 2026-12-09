add_library(sn2_minhook STATIC
  third_party/minhook/src/buffer.c
  third_party/minhook/src/hook.c
  third_party/minhook/src/trampoline.c
  third_party/minhook/src/hde/hde64.c
)
target_include_directories(sn2_minhook PUBLIC
  third_party/minhook/include
)
target_include_directories(sn2_minhook PRIVATE
  third_party/minhook/src
  third_party/minhook/src/hde
)
target_compile_options(sn2_minhook PRIVATE -mcrtdll=ucrt)

add_library(sn2_loader SHARED
  src/dllmain.cpp
  src/loader.cpp
  src/commands.cpp
  src/config.cpp
  src/crashlog.cpp
  src/events.cpp
  src/clipboard.cpp
  src/hook_manager.cpp
  src/shell.cpp
  src/plugin_loader.cpp
  src/manifest.cpp
  src/json.cpp
  src/log.cpp
  src/overlay.cpp
  src/paths.cpp
  src/proxy.cpp
  src/symbols.cpp
  src/sha256.cpp
)

target_include_directories(sn2_loader PRIVATE src)
target_include_directories(sn2_loader PUBLIC ${CMAKE_SOURCE_DIR}/sdk/include)
target_link_libraries(sn2_loader PRIVATE sn2_minhook)

target_compile_definitions(sn2_loader PRIVATE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  UNICODE
  _UNICODE
  _WIN32_WINNT=0x0A00
  SN2_LOADER_VERSION="${PROJECT_VERSION}"
)

set_target_properties(sn2_loader PROPERTIES
  PREFIX ""
  OUTPUT_NAME "dwmapi"
  SUFFIX ".dll"
)

target_compile_options(sn2_loader PRIVATE
  -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wno-cast-function-type
  -Wno-attributes -mcrtdll=ucrt
)
target_link_options(sn2_loader PRIVATE
  -static -static-libgcc -static-libstdc++
  -mcrtdll=ucrt
)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_compile_options(sn2_loader PRIVATE -O2)
  target_link_options(sn2_loader PRIVATE -s)
endif()
