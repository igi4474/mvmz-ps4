cmake_minimum_required(VERSION 3.16)
project(mvmz-ps4 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Keep local paths (user name, home folder) out of binaries: debug info, __FILE__, asserts.
set(MVMZ_PREFIX_MAP_FROM "$ENV{HOME}" CACHE STRING "path prefix replaced by /build in binaries")
if(MVMZ_PREFIX_MAP_FROM)
  add_compile_options("-ffile-prefix-map=${MVMZ_PREFIX_MAP_FROM}=/build")
endif()

if(PS4)
  set(MVMZ_PLATFORM ps4)
  add_compile_definitions(MVMZ_PS4=1)
else()
  set(MVMZ_PLATFORM pc)
  add_compile_definitions(MVMZ_PC=1)
endif()

# ---------------------------------------------------------------- QuickJS-ng
# quickjs.c/.h are copied into the build tree and patched there (patches/quickjs), so the
# submodule stays pristine.
set(QJS_SRC ${CMAKE_SOURCE_DIR}/third_party/quickjs)
set(QJS_PATCHED ${CMAKE_BINARY_DIR}/qjs-patched)
file(GLOB QJS_PATCHES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/patches/quickjs/*.patch)
list(SORT QJS_PATCHES)
set(QJS_STAMP ${QJS_PATCHED}/.stamp)
add_custom_command(
  OUTPUT ${QJS_PATCHED}/quickjs.c ${QJS_PATCHED}/quickjs.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${QJS_PATCHED}
  COMMAND ${CMAKE_COMMAND} -E copy ${QJS_SRC}/quickjs.c ${QJS_SRC}/quickjs.h ${QJS_PATCHED}/
  COMMAND ${CMAKE_COMMAND} -DDIR=${QJS_PATCHED} -DPATCH_DIR=${CMAKE_SOURCE_DIR}/patches/quickjs -P ${CMAKE_SOURCE_DIR}/cmake/apply-patches.cmake
  DEPENDS ${QJS_SRC}/quickjs.c ${QJS_SRC}/quickjs.h ${QJS_PATCHES} ${CMAKE_SOURCE_DIR}/cmake/apply-patches.cmake
  COMMENT "Patching QuickJS")
add_library(quickjs STATIC
  ${QJS_PATCHED}/quickjs.c
  ${QJS_SRC}/dtoa.c
  ${QJS_SRC}/libregexp.c
  ${QJS_SRC}/libunicode.c)
target_include_directories(quickjs PUBLIC ${QJS_PATCHED} PRIVATE ${QJS_SRC})
target_compile_definitions(quickjs PRIVATE _GNU_SOURCE QUICKJS_NG_BUILD)
target_compile_options(quickjs PRIVATE -O2 -w)
if(NOT PS4)
  target_link_libraries(quickjs PUBLIC m)
endif()

# ---------------------------------------------------------------- host layer (shared by all programs)
add_library(mvmz_host STATIC
  src/host/clock.c
  src/host/log.c
  src/host/fileio.c
  src/host/jshost.c)
target_include_directories(mvmz_host PUBLIC src)
target_link_libraries(mvmz_host PUBLIC quickjs)
target_compile_options(mvmz_host PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---------------------------------------------------------------- Phase 1 spike programs
add_subdirectory(spike)

# ---------------------------------------------------------------- tests (PC)
if(NOT PS4)
  enable_testing()
  file(GLOB JS_TESTS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/js/*.js)
  foreach(t IN LISTS JS_TESTS)
    get_filename_component(n ${t} NAME_WE)
    add_test(NAME js_${n} COMMAND jsrun ${t})
    set_tests_properties(js_${n} PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  endforeach()
endif()
