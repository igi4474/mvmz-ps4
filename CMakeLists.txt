cmake_minimum_required(VERSION 3.16)
project(mvmz-ps4 C)

set(CMAKE_C_STANDARD 11)
# The release version: VERSION (one line, e.g. 0.1.0-alpha); also read by scripts/make-pkg.sh
file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION MVMZ_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/VERSION)
configure_file(cmake/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)
include_directories(${CMAKE_BINARY_DIR}/generated)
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

# ---------------------------------------------------------------- JS engine
# MVMZ_JS_ENGINE=bellard (default): Fabrice Bellard's QuickJS (third_party/quickjs-bellard, or
# MVMZ_BELLARD_SRC; patches/quickjs-bellard); our code sees it through a generated quickjs.h that
# maps the few quickjs-ng calls that differ. 15-18% faster than quickjs-ng on the PS4 (run 4).
# MVMZ_JS_ENGINE=ng: QuickJS-ng (third_party/quickjs, patches/quickjs), kept for comparison.
# The engine sources are copied into the build tree and patched there; the originals stay pristine.
set(MVMZ_JS_ENGINE "bellard" CACHE STRING "JS engine: bellard (QuickJS) or ng (QuickJS-ng)")
set(MVMZ_BELLARD_SRC "${CMAKE_SOURCE_DIR}/third_party/quickjs-bellard" CACHE PATH "Bellard QuickJS source folder")
if(MVMZ_JS_ENGINE STREQUAL "bellard")
  if(NOT EXISTS "${MVMZ_BELLARD_SRC}/quickjs.c")
    message(FATAL_ERROR "MVMZ_BELLARD_SRC must point at Bellard's QuickJS sources")
  endif()
  file(READ "${MVMZ_BELLARD_SRC}/VERSION" QJS_BELLARD_VERSION)
  string(STRIP "${QJS_BELLARD_VERSION}" QJS_BELLARD_VERSION)
  set(QJS_SRC ${MVMZ_BELLARD_SRC})
  set(QJS_PATCHED ${CMAKE_BINARY_DIR}/qjs-bellard-patched)
  set(QJS_PATCH_DIR ${CMAKE_SOURCE_DIR}/patches/quickjs-bellard)
  set(QJS_BELLARD_PATCHED ${QJS_PATCHED})
  configure_file(cmake/quickjs-bellard-api.h.in ${CMAKE_BINARY_DIR}/qjs-bellard-api/quickjs.h @ONLY)
else()
  set(QJS_SRC ${CMAKE_SOURCE_DIR}/third_party/quickjs)
  set(QJS_PATCHED ${CMAKE_BINARY_DIR}/qjs-patched)
  set(QJS_PATCH_DIR ${CMAKE_SOURCE_DIR}/patches/quickjs)
endif()
file(GLOB QJS_PATCHES CONFIGURE_DEPENDS ${QJS_PATCH_DIR}/*.patch)
list(SORT QJS_PATCHES)
add_custom_command(
  OUTPUT ${QJS_PATCHED}/quickjs.c ${QJS_PATCHED}/quickjs.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${QJS_PATCHED}
  COMMAND ${CMAKE_COMMAND} -E copy ${QJS_SRC}/quickjs.c ${QJS_SRC}/quickjs.h ${QJS_PATCHED}/
  COMMAND ${CMAKE_COMMAND} -DDIR=${QJS_PATCHED} -DPATCH_DIR=${QJS_PATCH_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/apply-patches.cmake
  DEPENDS ${QJS_SRC}/quickjs.c ${QJS_SRC}/quickjs.h ${QJS_PATCHES} ${CMAKE_SOURCE_DIR}/cmake/apply-patches.cmake
  COMMENT "Patching QuickJS (${MVMZ_JS_ENGINE})")
if(MVMZ_JS_ENGINE STREQUAL "bellard")
  add_library(quickjs STATIC
    ${QJS_PATCHED}/quickjs.c
    ${QJS_SRC}/dtoa.c
    ${QJS_SRC}/libregexp.c
    ${QJS_SRC}/libunicode.c
    ${QJS_SRC}/cutils.c)
  target_include_directories(quickjs PUBLIC ${CMAKE_BINARY_DIR}/qjs-bellard-api PRIVATE ${QJS_SRC})
  target_compile_definitions(quickjs PRIVATE _GNU_SOURCE CONFIG_VERSION="${QJS_BELLARD_VERSION}")
else()
  add_library(quickjs STATIC
    ${QJS_PATCHED}/quickjs.c
    ${QJS_SRC}/dtoa.c
    ${QJS_SRC}/libregexp.c
    ${QJS_SRC}/libunicode.c)
  target_include_directories(quickjs PUBLIC ${QJS_PATCHED} PRIVATE ${QJS_SRC})
  target_compile_definitions(quickjs PRIVATE _GNU_SOURCE QUICKJS_NG_BUILD)
endif()
if(PS4)
  target_include_directories(quickjs PRIVATE src/platform/ps4/include)   # malloc_np.h shim
else()
  target_link_libraries(quickjs PUBLIC m)
endif()

# Optimisation of the interpreter (Phase 2 measurement, docs/PHASE1-GATE.md): level, LTO, PGO.
# PGO: configure with MVMZ_PGO_GEN=ON (PC, clang), run the workloads, merge the .profraw files
# with llvm-profdata, then build with MVMZ_PGO_USE=<file.profdata> (PC or PS4: same clang 18).
option(MVMZ_QJS_PROFILE "QuickJS polls the interrupt handler on every call (sampling profiler builds only)" OFF)
if(MVMZ_QJS_PROFILE)
  target_compile_definitions(quickjs PRIVATE JS_INTERRUPT_COUNTER_INIT=1)
endif()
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
  src/host/jshost.c
  src/host/workers.c
  src/host/jitprobe.c
  src/js/strres.c)
target_include_directories(mvmz_host PUBLIC src)
target_link_libraries(mvmz_host PUBLIC mvmz_jslayer quickjs)
target_compile_options(mvmz_host PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---------------------------------------------------------------- libraries compiled from source
include(cmake/deps.cmake)

# ---------------------------------------------------------------- PS4 platform
if(PS4)
  file(GLOB PS4_COMPAT_SRC CONFIGURE_DEPENDS src/platform/ps4/compat/*.c)
  # Sony's mspace needed its own malloc_usable_size; mimalloc brings the right one (cmake/deps.cmake)
  list(FILTER PS4_COMPAT_SRC EXCLUDE REGEX "malloc_usable_size\\.c$")
  # SDL2 from scripts/build-deps-ps4.sh (built with the prefix map), not the shared toolchain copy
  set(MVMZ_PS4_DEPS ${CMAKE_SOURCE_DIR}/build-ps4-deps CACHE PATH "PS4 dependencies (scripts/build-deps-ps4.sh)")
  if(NOT EXISTS ${MVMZ_PS4_DEPS}/lib/libSDL2.a)
    message(FATAL_ERROR "Run scripts/build-deps-ps4.sh first (no ${MVMZ_PS4_DEPS}/lib/libSDL2.a)")
  endif()
  add_library(mvmz_ps4 STATIC src/platform/ps4/ps4main.c src/platform/ps4/memstat.c src/platform/ps4/alloc_check.c
    ${PS4_COMPAT_SRC})
  target_include_directories(mvmz_ps4 PUBLIC src ${MVMZ_PS4_DEPS}/include/SDL2)
  target_compile_definitions(mvmz_ps4 PUBLIC _REENTRANT)
  target_compile_options(mvmz_ps4 PRIVATE -Wall)
  target_link_libraries(mvmz_ps4 PUBLIC mimalloc)   # the allocator for the whole program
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
  # every PS4 program writes a link map next to it (checked by cmake/check-allocator.sh)
  target_link_options(mvmz_ps4 INTERFACE "-Map=$<TARGET_FILE:$<TARGET_PROPERTY:NAME>>.map")
  function(mvmz_ps4_check_allocator tgt)
    add_custom_command(TARGET ${tgt} POST_BUILD VERBATIM
      COMMAND ${CMAKE_SOURCE_DIR}/cmake/check-allocator.sh $<TARGET_FILE:${tgt}> $<TARGET_FILE:${tgt}>.map)
  endfunction()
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
# the JS engine layer on QuickJS (src/js/mvmz_js.h); the JSC one is in spike/ for now
add_library(mvmz_jslayer STATIC src/js/mvmz_js_qjs.c)
target_include_directories(mvmz_jslayer PUBLIC src)
target_link_libraries(mvmz_jslayer PUBLIC quickjs)
target_compile_options(mvmz_jslayer PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_library(mvmz_webgl STATIC src/webgl/webgl.c)
target_include_directories(mvmz_webgl PUBLIC src)
target_link_libraries(mvmz_webgl PUBLIC mvmz_jslayer mvmz_host mvmz_gl)
target_compile_options(mvmz_webgl PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---------------------------------------------------------------- the runtime (Phase 2)
# JS half of the browser environment, embedded in load order (src/js/prelude.h)
set(MVMZ_PRELUDE
  src/dom/core.js src/dom/dom.js src/dom/net.js src/dom/media.js src/dom/canvas2d.js src/audio/webaudio.js
  src/dom/window.js src/input/input.js src/webgl/webgl1-consts.js src/webgl/webgl.js src/nwjs/nwjs.js src/dom/boot.js)
list(TRANSFORM MVMZ_PRELUDE PREPEND ${CMAKE_SOURCE_DIR}/)
string(REPLACE ";" "|" MVMZ_PRELUDE_ARG "${MVMZ_PRELUDE}")
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/prelude_gen.c
  COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_BINARY_DIR}/prelude_gen.c -DFILES=${MVMZ_PRELUDE_ARG} -DBASE=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/embed-js.cmake
  DEPENDS ${MVMZ_PRELUDE} ${CMAKE_SOURCE_DIR}/cmake/embed-js.cmake
  COMMENT "Embedding the JS prelude"
  VERBATIM)
add_library(mvmz_runtime STATIC
  src/js/runtime.c src/js/engine.c src/js/loop.c src/js/stats.c src/js/sampler.c src/net/files.c src/net/text.c src/media/image.c src/media/stb_impl.c src/nwjs/fs.c src/nwjs/zlib.c src/nwjs/hash.c src/nwjs/lzstring.c
  src/canvas/c2d.c src/canvas/font.c src/audio/mixer.c src/audio/audio_js.c
  ${CMAKE_BINARY_DIR}/prelude_gen.c)
target_include_directories(mvmz_runtime PUBLIC src ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(mvmz_runtime PUBLIC mvmz_host mvmz_webgl pixman freetype vorbis)
target_compile_options(mvmz_runtime PRIVATE -Wall -Wextra -Wno-unused-parameter)
set_source_files_properties(src/media/stb_impl.c PROPERTIES COMPILE_OPTIONS "-w;-O2")
# launcher UI: game picker, in-game menu (DESIGN 5.12)
add_library(mvmz_ui STATIC src/ui/ui_gl.c src/ui/ui_common.c src/ui/picker.c src/ui/menu.c src/ui/settings.c src/ui/music.c)
target_link_libraries(mvmz_ui PUBLIC mvmz_runtime)
target_compile_options(mvmz_ui PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(PS4)
  # the PS4 app: picker, then one game on the runtime (src/platform/ps4/launcher.c); eboot.bin by scripts/build-ps4.sh
  add_executable(mvmz_app src/platform/ps4/launcher.c spike/jitbench.c)   # jitbench: launch.txt jit-bench
  mvmz_ps4_check_allocator(mvmz_app)
  target_link_libraries(mvmz_app PRIVATE mvmz_ui mvmz_runtime mvmz_ps4 m)
  target_include_directories(mvmz_app PRIVATE ${CMAKE_SOURCE_DIR})
  target_compile_options(mvmz_app PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(NOT PS4)
  add_executable(mvmz src/platform/pc/main.c)
  target_link_libraries(mvmz PRIVATE mvmz_runtime m)
  target_compile_options(mvmz PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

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
  # API tests: each tests/api/*.js (but lib.js) runs in the runtime against a copy of the fixture
  # game (the fs tests write into it). With JSC configured (spike/: mvmz_jsc), each runs on both
  # engines: api_* on QuickJS, jsc_api_* on JSC.
  file(GLOB API_TESTS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/api/*.js)
  list(FILTER API_TESTS EXCLUDE REGEX "/(lib|saves|pads)\\.js$")
  set(API_ENGINES "api;mvmz")
  if(TARGET mvmz_jsc)
    list(APPEND API_ENGINES "jsc_api;mvmz_jsc")
  endif()
  set(API_PASS PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL|RESULT: [0-9]+ failed")
  list(LENGTH API_ENGINES n_api)
  math(EXPR n_api "${n_api} - 1")
  foreach(k RANGE 0 ${n_api} 2)
    math(EXPR k1 "${k} + 1")
    list(GET API_ENGINES ${k} pre)
    list(GET API_ENGINES ${k1} prog)
    foreach(t IN LISTS API_TESTS)
      get_filename_component(n ${t} NAME_WE)
      add_test(NAME ${pre}_${n}
        COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY
                sh -c "rm -rf ${pre}-${n} && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture ${pre}-${n} && $<TARGET_FILE:${prog}> --virtual-clock --frames 20000 --test ${CMAKE_SOURCE_DIR}/tests/api/lib.js --test ${t} ${pre}-${n}")
      set_tests_properties(${pre}_${n} PROPERTIES ${API_PASS})
    endforeach()
    # saves.js: the fixture as a game in a PS4-like data folder, with the user folder elsewhere in it
    foreach(layout IN ITEMS "ps4;user/fixture" "prefix;games/fixture-user")
      list(GET layout 0 n)
      list(GET layout 1 user)
      set(d ${pre}-saves-${n}/data/mvmz-ps4)
      add_test(NAME ${pre}_saves_${n}
        COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY
                sh -c "rm -rf ${pre}-saves-${n} && mkdir -p ${d}/games && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture ${d}/games/fixture && $<TARGET_FILE:${prog}> --virtual-clock --frames 20000 --user ${d}/${user} --test ${CMAKE_SOURCE_DIR}/tests/api/lib.js --test ${CMAKE_SOURCE_DIR}/tests/api/saves.js ${d}/games/fixture")
      set_tests_properties(${pre}_saves_${n} PROPERTIES ${API_PASS})
    endforeach()
    add_test(NAME ${pre}_pads
      COMMAND ${CMAKE_COMMAND} -E env --unset=DISPLAY MVMZ_TEST_PADS=1
              sh -c "rm -rf ${pre}-pads && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture ${pre}-pads && $<TARGET_FILE:${prog}> --virtual-clock --frames 20000 --stats 1 --test ${CMAKE_SOURCE_DIR}/tests/api/lib.js --test ${CMAKE_SOURCE_DIR}/tests/api/pads.js ${pre}-pads")
    set_tests_properties(${pre}_pads PROPERTIES ${API_PASS})
  endforeach()
  add_executable(ui_shots tests/ui/ui_shots.c)
  target_link_libraries(ui_shots PRIVATE mvmz_ui mvmz_gl m)
  add_test(NAME ui_shots
    COMMAND sh -c "rm -rf ui-shots && mkdir -p ui-shots/settings ui-shots/games && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture ui-shots/games/fixture && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture ui-shots/games/fixture-two && cp -r ${CMAKE_SOURCE_DIR}/tests/api/fixture 'ui-shots/games/bad\\name' && mkdir -p ui-shots/games/not-a-game && $<TARGET_FILE:ui_shots> ${CMAKE_SOURCE_DIR}/assets/fonts ui-shots/games ui-shots/settings ui-shots/out")
  set_tests_properties(ui_shots PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all passed" FAIL_REGULAR_EXPRESSION "FAIL")
  add_executable(jitprobe_test tests/c/jitprobe_test.c)
  target_link_libraries(jitprobe_test PRIVATE mvmz_host)
  add_test(NAME c_jitprobe COMMAND jitprobe_test)
  add_executable(settings_test tests/c/settings_test.c)
  target_link_libraries(settings_test PRIVATE mvmz_ui mvmz_gl mvmz_host m)
  add_test(NAME c_settings COMMAND settings_test)
  set_tests_properties(c_settings PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  set_tests_properties(c_jitprobe PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  add_test(NAME sh_build_checks COMMAND sh ${CMAKE_SOURCE_DIR}/tests/sh/build-checks.sh ${CMAKE_SOURCE_DIR})
  set_tests_properties(sh_build_checks PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  add_executable(files_test tests/c/files_test.c src/net/files.c)
  target_include_directories(files_test PRIVATE src)
  add_test(NAME c_files COMMAND files_test)
  set_tests_properties(c_files PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  add_executable(strres_test tests/c/strres_test.c)
  target_link_libraries(strres_test PRIVATE mvmz_host quickjs m)
  add_test(NAME c_strres COMMAND strres_test)
  set_tests_properties(c_strres PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL")
  # font layer with AddressSanitizer (font.c compiled into the test, not taken from the runtime)
  add_executable(font_test tests/c/font_test.c src/canvas/font.c)
  target_include_directories(font_test PRIVATE src)
  target_link_libraries(font_test PRIVATE mvmz_host pixman freetype m)
  target_compile_options(font_test PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_options(font_test PRIVATE -fsanitize=address)
  add_executable(audio_test tests/c/audio_test.c src/audio/mixer.c)
  target_include_directories(audio_test PRIVATE src)
  target_link_libraries(audio_test PRIVATE mvmz_host vorbis m)
  target_compile_options(audio_test PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
  target_link_options(audio_test PRIVATE -fsanitize=address)
  add_test(NAME c_audio COMMAND audio_test ${CMAKE_SOURCE_DIR}/tests/api/fixture/audio/chained.ogg)
  set_tests_properties(c_audio PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer")
  add_test(NAME c_font COMMAND font_test ${CMAKE_SOURCE_DIR}/tests/api/fixture/fonts/DejaVuSansMono.ttf)
  set_tests_properties(c_font PROPERTIES PASS_REGULAR_EXPRESSION "RESULT: all [0-9]+ passed" FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer")
endif()
