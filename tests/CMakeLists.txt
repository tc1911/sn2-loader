# Every test runs on the host. In the Windows cross build that means Wine.
if(CMAKE_HOST_UNIX AND WIN32)
  find_program(SN2_WINE wine)
  if(NOT SN2_WINE)
    message(WARNING "wine not found; Windows tests will not run")
  endif()
  set(SN2_TEST_RUNNER "${SN2_WINE}")
else()
  set(SN2_TEST_RUNNER "")
endif()

function(sn2_add_test name target)
  if(SN2_TEST_RUNNER)
    add_test(NAME ${name} COMMAND ${SN2_TEST_RUNNER} "$<TARGET_FILE:${target}>" ${ARGN})
  else()
    add_test(NAME ${name} COMMAND "$<TARGET_FILE:${target}>" ${ARGN})
  endif()
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "WINEDEBUG=-all" TIMEOUT 30)
endfunction()

# Cross-target helper: static runtime, UCRT, no libstdc++/libgcc/winpthread.
function(sn2_static_runtime target)
  if(MINGW)
    target_compile_options(${target} PRIVATE -mcrtdll=ucrt)
    target_link_options(${target} PRIVATE
      -static -static-libgcc -static-libstdc++ -mcrtdll=ucrt)
  endif()
endfunction()

add_executable(test_sha256 test_sha256.cpp
  ${CMAKE_SOURCE_DIR}/loader/src/sha256.cpp)
target_include_directories(test_sha256 PRIVATE
  ${CMAKE_SOURCE_DIR}/loader/src)
target_compile_options(test_sha256 PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(test_sha256 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
sn2_static_runtime(test_sha256)
sn2_add_test(sha256 test_sha256)

if(WIN32)
  add_executable(smoke_host smoke_host.cpp)
  target_compile_definitions(smoke_host PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(smoke_host PRIVATE
    -Wall -Wextra -Wno-cast-function-type)
  target_link_libraries(smoke_host PRIVATE shell32)
  sn2_static_runtime(smoke_host)

  add_executable(hook_smoke hook_smoke.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/hook_manager.cpp)
  target_include_directories(hook_smoke PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_definitions(hook_smoke PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(hook_smoke PRIVATE
    -Wall -Wextra -Wno-cast-function-type)
  target_link_libraries(hook_smoke PRIVATE sn2_minhook)
  sn2_static_runtime(hook_smoke)

  add_executable(clipboard_smoke clipboard_smoke.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/clipboard.cpp)
  target_include_directories(clipboard_smoke PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_definitions(clipboard_smoke PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(clipboard_smoke PRIVATE
    -Wall -Wextra -Wno-cast-function-type)
  sn2_static_runtime(clipboard_smoke)

  add_executable(symbols_smoke symbols_smoke.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/symbols.cpp)
  target_include_directories(symbols_smoke PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_definitions(symbols_smoke PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(symbols_smoke PRIVATE
    -Wall -Wextra -Wno-cast-function-type)
  sn2_static_runtime(symbols_smoke)

  set(SMOKE_DIR "${CMAKE_BINARY_DIR}/smoke")
  add_custom_target(stage_smoke ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SMOKE_DIR}/mods/hello"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${SMOKE_DIR}/mods/base"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:sn2_loader>" "${SMOKE_DIR}/sn2loader_test.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:hello_plugin>" "${SMOKE_DIR}/mods/hello/hello.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_SOURCE_DIR}/examples/hello-plugin/mod.json"
      "${SMOKE_DIR}/mods/hello/mod.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:base_plugin>" "${SMOKE_DIR}/mods/base/base.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_SOURCE_DIR}/examples/base-plugin/mod.json"
      "${SMOKE_DIR}/mods/base/mod.json"
    COMMENT "Staging loader smoke test"
  )
  add_dependencies(stage_smoke sn2_loader hello_plugin base_plugin)
  add_dependencies(smoke_host stage_smoke)

  sn2_add_test(loader_smoke smoke_host "${SMOKE_DIR}/sn2loader_test.dll")
  sn2_add_test(hook_smoke hook_smoke)
  sn2_add_test(symbols_smoke symbols_smoke)
  sn2_add_test(clipboard_smoke clipboard_smoke)
else()
  add_executable(test_json test_json.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/json.cpp)
  target_include_directories(test_json PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_options(test_json PRIVATE -Wall -Wextra -Wpedantic)
  sn2_add_test(json test_json)

  add_executable(test_manifest test_manifest.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/json.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/manifest.cpp)
  target_include_directories(test_manifest PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src
    ${CMAKE_SOURCE_DIR}/sdk/include)
  target_compile_options(test_manifest PRIVATE -Wall -Wextra -Wpedantic)
  sn2_add_test(manifest test_manifest)

  add_executable(test_config test_config.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/config.cpp)
  target_include_directories(test_config PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_options(test_config PRIVATE -Wall -Wextra -Wpedantic)
  sn2_add_test(config test_config)

  add_executable(test_shell test_shell.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/shell.cpp)
  target_include_directories(test_shell PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src)
  target_compile_options(test_shell PRIVATE -Wall -Wextra -Wpedantic)
  sn2_add_test(shell test_shell)

  add_executable(test_commands test_commands.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/commands.cpp
    ${CMAKE_SOURCE_DIR}/loader/src/config.cpp)
  target_include_directories(test_commands PRIVATE
    ${CMAKE_SOURCE_DIR}/loader/src
    ${CMAKE_SOURCE_DIR}/sdk/include)
  target_compile_options(test_commands PRIVATE -Wall -Wextra -Wpedantic)
  sn2_add_test(commands test_commands)
endif()

# The symbol generator's --verify mode runs without the game or its PDB and
# catches drift between tools/gen_symbols.py and the committed header.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(NAME symbol_table
    COMMAND ${Python3_EXECUTABLE}
            "${CMAKE_SOURCE_DIR}/tools/gen_symbols.py" --verify)
endif()
