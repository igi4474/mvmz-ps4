# Phase 1 feasibility spike programs.
set(SPIKE_WARN -Wall -Wextra -Wno-unused-parameter)

add_library(spike_lib STATIC jsbench.c headless.c glprobe.c render.c execmem.c fullframe.c)
target_include_directories(spike_lib PUBLIC ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(spike_lib PUBLIC mvmz_host mvmz_gl mvmz_webgl mvmz_runtime)
target_compile_definitions(spike_lib PRIVATE MVMZ_SPIKE_LIB=1)
target_compile_options(spike_lib PRIVATE ${SPIKE_WARN})

if(PS4)
  add_executable(spike_app spike_app.c)
  target_link_libraries(spike_app PRIVATE spike_lib mvmz_ps4)
  mvmz_ps4_check_allocator(spike_app)
  target_compile_options(spike_app PRIVATE ${SPIKE_WARN})
else()
  add_executable(spike_app spike_app.c)
  target_link_libraries(spike_app PRIVATE spike_lib m)
  target_compile_options(spike_app PRIVATE ${SPIKE_WARN})
  # stand-alone tools
  add_executable(jsbench jsbench.c)
  add_executable(headless headless.c fullframe.c ${CMAKE_SOURCE_DIR}/src/js/sampler.c)
  foreach(t jsbench headless)
    target_include_directories(${t} PRIVATE ${CMAKE_SOURCE_DIR})
    target_link_libraries(${t} PRIVATE mvmz_host m)
    target_compile_options(${t} PRIVATE ${SPIKE_WARN})
  endforeach()
  add_executable(headless_gl headless_gl.c)
  target_link_libraries(headless_gl PRIVATE spike_lib m)
  target_compile_options(headless_gl PRIVATE ${SPIKE_WARN})
  add_executable(jitbench jitbench_main.c jitbench.c)
  target_include_directories(jitbench PRIVATE ${CMAKE_SOURCE_DIR})
  target_link_libraries(jitbench PRIVATE mvmz_host m)
  target_compile_options(jitbench PRIVATE ${SPIKE_WARN} -O2)
  add_executable(jsrun jsrun.c)
  target_include_directories(jsrun PRIVATE ${CMAKE_SOURCE_DIR})
  target_link_libraries(jsrun PRIVATE mvmz_host m)
endif()

# JSC trial (docs/JSC-STUDY.md §11): mz-bench headless on QuickJS and JavaScriptCore in one program.
# Built only with -DMVMZ_JSC_DIR=<JavaScriptCore build dir> (scripts/build-jsc.sh ps4|pc;
# scripts/build-ps4.sh --jsc passes all three); JSC, WTF, ICU and (PS4) libc++ 18 are not yet part of the app.
set(MVMZ_LIBUNWIND "" CACHE PATH "libunwind 18 install dir (scripts/build-jsc.sh ps4)")
set(MVMZ_JSC_DIR "" CACHE PATH "JavaScriptCore build dir for the JSC trial (empty: not built)")
set(MVMZ_LIBCXX "" CACHE PATH "PS4: libc++ 18 install dir (scripts/build-jsc.sh ps4)")
set(MVMZ_ICU "" CACHE PATH "PS4: ICU install dir with formatting (scripts/build-jsc.sh ps4)")
if(MVMZ_JSC_DIR)
  set(JSC_LIBS ${MVMZ_JSC_DIR}/lib/libJavaScriptCoreJIT.a ${MVMZ_JSC_DIR}/lib/libJavaScriptCore.a
      ${MVMZ_JSC_DIR}/lib/libWTF.a ${MVMZ_JSC_DIR}/lib/libbmalloc.a)
  # jsc_datalog.cpp uses WTF's C++ headers (C++23): compiled with the compiler and libc++ JSC was
  # built with, outside the C project (PS4: ps4-c++.sh, libc++ 18; PC: clang++)
  set(JSC_SHIM_FLAGS -std=c++23 -O2 -DNDEBUG -fno-exceptions -fno-rtti -fPIC -D__cpp_concepts=202002 -Wno-builtin-macro-redefined -DBUILDING_WITH_CMAKE=1 -DHAVE_CONFIG_H=1
      -DSTATICALLY_LINKED_WITH_WTF -DSTATICALLY_LINKED_WITH_bmalloc -DBUILDING_JSCONLY__
      -I${MVMZ_JSC_DIR} -I${MVMZ_JSC_DIR}/WTF/Headers -I${MVMZ_JSC_DIR}/bmalloc/Headers)
  if(PS4)
    set(JSC_SHIM_CXX env MVMZ_LIBCXX=${MVMZ_LIBCXX} ${CMAKE_SOURCE_DIR}/cmake/jsc/ps4-c++.sh)
  else()
    set(JSC_SHIM_CXX clang++)
  endif()
  set(JSC_SHIM_OBJ ${CMAKE_CURRENT_BINARY_DIR}/jsc_datalog.o ${CMAKE_CURRENT_BINARY_DIR}/jsc_fastcall.o
      ${CMAKE_CURRENT_BINARY_DIR}/mvmz_js_jsc.o)
  foreach(shim jsc/jsc_datalog jsc/jsc_fastcall ../src/js/mvmz_js_jsc)
    get_filename_component(shim_name ${shim} NAME)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${shim_name}.o
      COMMAND ${JSC_SHIM_CXX} ${JSC_SHIM_FLAGS} -DMVMZ_JS_JSC=1 -I${CMAKE_SOURCE_DIR}/src
              -I${MVMZ_JSC_DIR}/JavaScriptCore/PrivateHeaders -I${MVMZ_JSC_DIR}/JavaScriptCore/Headers
              -c ${CMAKE_CURRENT_SOURCE_DIR}/${shim}.cpp -o ${CMAKE_CURRENT_BINARY_DIR}/${shim_name}.o
      DEPENDS ${shim}.cpp ${CMAKE_SOURCE_DIR}/src/js/mvmz_js.h VERBATIM)
  endforeach()
  # the WebGL binding and the render harness once more, on the JSC side of the engine layer
  add_library(jsc_webgl OBJECT ${CMAKE_SOURCE_DIR}/src/webgl/webgl.c)
  target_compile_definitions(jsc_webgl PRIVATE MVMZ_JS_JSC=1)
  target_include_directories(jsc_webgl PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party)
  target_link_libraries(jsc_webgl PRIVATE mvmz_gl mvmz_host)
  target_compile_options(jsc_webgl PRIVATE -Wall -Wextra -Wno-unused-parameter)
  # the runtime's other bindings on the JSC side, as they are ported to the engine layer (not linked
  # yet: built so the JSC side keeps compiling)
  add_library(jsc_runtime OBJECT ${CMAKE_SOURCE_DIR}/src/canvas/c2d.c ${CMAKE_SOURCE_DIR}/src/audio/audio_js.c
    ${CMAKE_SOURCE_DIR}/src/nwjs/fs.c ${CMAKE_SOURCE_DIR}/src/nwjs/zlib.c ${CMAKE_SOURCE_DIR}/src/nwjs/hash.c
    ${CMAKE_SOURCE_DIR}/src/nwjs/lzstring.c ${CMAKE_SOURCE_DIR}/src/media/image.c ${CMAKE_SOURCE_DIR}/src/net/text.c
    ${CMAKE_SOURCE_DIR}/src/js/loop.c ${CMAKE_SOURCE_DIR}/src/js/runtime.c ${CMAKE_SOURCE_DIR}/src/js/engine.c
    ${CMAKE_SOURCE_DIR}/src/host/jshost.c)
  target_compile_definitions(jsc_runtime PRIVATE MVMZ_JS_JSC=1)
  target_include_directories(jsc_runtime PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/third_party)
  target_link_libraries(jsc_runtime PRIVATE mvmz_host pixman freetype vorbis)
  target_compile_options(jsc_runtime PRIVATE -Wall -Wextra -Wno-unused-parameter)
  add_library(jsc_render OBJECT render.c)   # the headless renderer (jsc_headless) for JSC
  target_compile_definitions(jsc_render PRIVATE MVMZ_JS_JSC=1)
  target_include_directories(jsc_render PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party)
  target_link_libraries(jsc_render PRIVATE mvmz_gl mvmz_host)
  add_executable(jsc_trial jsc/jsc_trial.c jsc/jsc_headless.c jsc/callbench.c ${JSC_SHIM_OBJ}
                 $<TARGET_OBJECTS:jsc_webgl> $<TARGET_OBJECTS:jsc_render>)
  target_include_directories(jsc_trial PRIVATE ${MVMZ_JSC_DIR}/JavaScriptCore/Headers)
  target_compile_definitions(jsc_trial PRIVATE MVMZ_JSC_LIB=1)
  if(PS4)
    mvmz_ps4_check_allocator(jsc_trial)
  endif()
  target_compile_options(jsc_trial PRIVATE ${SPIKE_WARN})
  if(PS4)
    if(NOT MVMZ_LIBCXX OR NOT MVMZ_ICU)
      message(FATAL_ERROR "MVMZ_JSC_DIR on the PS4 needs MVMZ_LIBCXX (libc++ 18) and MVMZ_ICU")
    endif()
    # libunwind 18 from scripts/build-jsc.sh (the toolchain's prebuilt one holds local paths)
    if(MVMZ_LIBUNWIND)
      set(JSC_UNWIND ${MVMZ_LIBUNWIND}/lib/libunwind.a)
    else()
      message(WARNING "MVMZ_LIBUNWIND not set: linking the toolchain's libunwind (not for releases)")
      set(JSC_UNWIND unwind)
    endif()
    # PacBrew's PS4 ICU lacks formatting (UCONFIG_NO_FORMATTING): our own build, same version
    # jsc_cpus.c: CPU masks of the game thread and of every thread JSC starts (pthread_create wrapped)
    target_sources(jsc_trial PRIVATE jsc/jsc_cpus.c)
    target_link_options(jsc_trial PRIVATE "LINKER:--wrap=pthread_create")
    target_link_libraries(jsc_trial PRIVATE spike_lib mvmz_ps4 ${JSC_LIBS} ${MVMZ_ICU}/lib/libicui18n.a
                          ${MVMZ_ICU}/lib/libicuuc.a ${MVMZ_ICU}/lib/libicudata.a ${MVMZ_LIBCXX}/lib/libc++.a
                          ${MVMZ_LIBCXX}/lib/libc++abi.a ${JSC_UNWIND})
  else()
    # the JSC archives refer to each other both ways (the PS4 link rule groups everything already)
    target_link_libraries(jsc_trial PRIVATE spike_lib "$<LINK_GROUP:RESCAN,${JSC_LIBS}>" icui18n icuuc icudata stdc++ atomic dl pthread m)
  endif()

  # The runtime on JSC: every binding, the loop and the runtime host compiled for JSC
  # (jsc_runtime, jsc_webgl); the engine-neutral parts (files, fonts, mixer, stats, the prelude)
  # come from mvmz_runtime, and strres keeps its QuickJS sandbox (mvmz_host). PC: mvmz_jsc, the
  # PC program (src/platform/pc/main.c) on JSC.
  if(PS4)
    # The PS4 app with both engines (src/js/engine.h): the launcher, QuickJS's runtime from
    # mvmz_runtime and JSC's from jsc_runtime (renamed: runtime.h, loop.h, audio_js.h, webgl.h);
    # JSC runs when its JIT can, QuickJS otherwise. Eboot in build-ps4/jsc-app
    # (scripts/build-ps4.sh); the release pkg (make-pkg.sh app) is made from it when it exists.
    add_executable(mvmz_app_jsc ${CMAKE_SOURCE_DIR}/src/platform/ps4/launcher.c ${CMAKE_SOURCE_DIR}/spike/jitbench.c
                   jsc/jsc_cpus.c ${JSC_SHIM_OBJ} $<TARGET_OBJECTS:jsc_runtime> $<TARGET_OBJECTS:jsc_webgl>)
    target_compile_definitions(mvmz_app_jsc PRIVATE MVMZ_DUAL_ENGINE=1)
    # mvmz_runtime is an archive: a symbol both engine copies defined would resolve to one of them
    # without a link error. This check fails the build if any does.
    add_custom_command(TARGET mvmz_app_jsc POST_BUILD VERBATIM COMMAND_EXPAND_LISTS
      COMMAND ${CMAKE_SOURCE_DIR}/cmake/check-engines.sh $<TARGET_FILE:mvmz_runtime>
              $<TARGET_OBJECTS:jsc_runtime> $<TARGET_OBJECTS:jsc_webgl>)
    target_include_directories(mvmz_app_jsc PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/src)
    target_compile_options(mvmz_app_jsc PRIVATE -Wall -Wextra -Wno-unused-parameter)
    mvmz_ps4_check_allocator(mvmz_app_jsc)
    target_link_options(mvmz_app_jsc PRIVATE "LINKER:--wrap=pthread_create")
    target_link_libraries(mvmz_app_jsc PRIVATE mvmz_ui mvmz_runtime mvmz_ps4 ${JSC_LIBS} ${MVMZ_ICU}/lib/libicui18n.a
                          ${MVMZ_ICU}/lib/libicuuc.a ${MVMZ_ICU}/lib/libicudata.a ${MVMZ_LIBCXX}/lib/libc++.a
                          ${MVMZ_LIBCXX}/lib/libc++abi.a ${JSC_UNWIND} m)
  endif()
  if(NOT PS4)
    add_executable(mvmz_jsc ${CMAKE_SOURCE_DIR}/src/platform/pc/main.c ${JSC_SHIM_OBJ}
                   $<TARGET_OBJECTS:jsc_runtime> $<TARGET_OBJECTS:jsc_webgl>)
    target_compile_definitions(mvmz_jsc PRIVATE MVMZ_JS_JSC=1)
    target_compile_options(mvmz_jsc PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(mvmz_jsc PRIVATE mvmz_runtime "$<LINK_GROUP:RESCAN,${JSC_LIBS}>" icui18n icuuc icudata
                          stdc++ atomic dl pthread m)
  endif()
endif()
