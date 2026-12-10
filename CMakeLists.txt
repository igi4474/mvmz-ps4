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
# Optimisation of the interpreter (Phase 2 measurement, docs/PHASE1-GATE.md): level, LTO, PGO.
# PGO: configure with MVMZ_PGO_GEN=ON (PC, clang), run the workloads, merge the .profraw files
# with llvm-profdata, then build with MVMZ_PGO_USE=<file.profdata> (PC or PS4: same clang 18).
set(MVMZ_QJS_OPT "-O2" CACHE STRING "optimisation flags for QuickJS")
option(MVMZ_LTO "link-time optimisation (QuickJS and the programs)" OFF)
option(MVMZ_PGO_GEN "instrument QuickJS for profile-guided optimisation (PC)" OFF)
set(MVMZ_PGO_USE "" CACHE FILEPATH "llvm .profdata to optimise QuickJS with")
separate_arguments(MVMZ_QJS_OPT_LIST UNIX_COMMAND "${MVMZ_QJS_OPT}")
target_compile_options(quickjs PRIVATE ${MVMZ_QJS_OPT_LIST} -w)
if(MVMZ_LTO)
  target_compile_options(quickjs PRIVATE -flto=thin)
  if(NOT PS4)
    add_link_options(-flto=thin -fuse-ld=lld)
  endif()
endif()
if(MVMZ_PGO_GEN)
  target_compile_options(quickjs PRIVATE -fprofile-instr-generate)
  add_link_options(-fprofile-instr-generate)
endif()
if(MVMZ_PGO_USE)
  target_compile_options(quickjs PRIVATE -fprofile-instr-use=${MVMZ_PGO_USE} -Wno-profile-instr-unprofiled
                         -Wno-profile-instr-out-of-date -Wno-backend-plugin)
endif()
if(PS4)
  target_include_directories(quickjs PRIVATE src/platform/ps4/include)   # malloc_np.h shim
else()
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

# ---------------------------------------------------------------- PS4 platform
if(PS4)
  file(GLOB PS4_COMPAT_SRC CONFIGURE_DEPENDS src/platform/ps4/compat/*.c)
  # SDL2 from scripts/build-deps-ps4.sh (built with the prefix map), not the shared toolchain copy
  set(MVMZ_PS4_DEPS ${CMAKE_SOURCE_DIR}/build-ps4-deps CACHE PATH "PS4 dependencies (scripts/build-deps-ps4.sh)")
  if(NOT EXISTS ${MVMZ_PS4_DEPS}/lib/libSDL2.a)
    message(FATAL_ERROR "Run scripts/build-deps-ps4.sh first (no ${MVMZ_PS4_DEPS}/lib/libSDL2.a)")
  endif()
  add_library(mvmz_ps4 STATIC src/platform/ps4/ps4main.c ${PS4_COMPAT_SRC})
  target_include_directories(mvmz_ps4 PUBLIC src ${MVMZ_PS4_DEPS}/include/SDL2)
  target_compile_definitions(mvmz_ps4 PUBLIC _REENTRANT)
  target_compile_options(mvmz_ps4 PRIVATE -Wall)
  # SDL2 (PacBrew) and the Sony libraries it needs, as in its sdl2.pc
  target_link_libraries(mvmz_ps4 PUBLIC ${MVMZ_PS4_DEPS}/lib/libSDL2.a SceSystemService SceSysUtil SceSysmodule SceUserService
                        SceAudioOut ScePad ScePigletv2VSH samplerate pthread m)
  # Raw ld.lld flags (the PS4 link calls ld.lld directly). From mkxp-z-ps4: musl/libkernel ABI
  # fixes in src/platform/ps4/compat are reached with --wrap; every exit path ends in
  # LoadExec("EXIT") (ps4main.c).
  set(MVMZ_PS4_WRAP clock_gettime clock_getres clock_settime clock_nanosleep pthread_condattr_setclock
      pthread_condattr_getclock timer_create sigaction signal kill raise pthread_kill sigaddset sigdelset
      sigismember sigprocmask pthread_sigmask sigaltstack sysconf getrlimit setrlimit fcntl chdir getcwd
      realpath fstatat open stat lstat access mkdir rmdir unlink rename chmod truncate utimes
      exit _exit _Exit)
  foreach(s IN LISTS MVMZ_PS4_WRAP)
    target_link_options(mvmz_ps4 INTERFACE "--wrap=${s}")
  endforeach()
  target_link_options(mvmz_ps4 INTERFACE -u __cxa_thread_atexit_impl)
endif()

# ---------------------------------------------------------------- GL
if(PS4)
  add_library(mvmz_gl STATIC src/gl/glctx_sdl.c)
  target_link_libraries(mvmz_gl PUBLIC mvmz_host mvmz_ps4)
else()
  add_library(mvmz_gl STATIC src/gl/glctx_egl.c)
  target_include_directories(mvmz_gl PUBLIC ${CMAKE_SOURCE_DIR}/third_party/khronos/include)
  target_link_libraries(mvmz_gl PUBLIC mvmz_host ${CMAKE_DL_LIBS})
endif()
target_include_directories(mvmz_gl PUBLIC src)
target_compile_options(mvmz_gl PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---------------------------------------------------------------- WebGL 1 binding
add_library(mvmz_webgl STATIC src/webgl/webgl.c)
target_include_directories(mvmz_webgl PUBLIC src)
target_link_libraries(mvmz_webgl PUBLIC mvmz_host mvmz_gl)
target_compile_options(mvmz_webgl PRIVATE -Wall -Wextra -Wno-unused-parameter)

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
