# C libraries compiled from source inside this build (PC and PS4 alike, so the prefix map and the
# compiler flags are ours): pixman (Canvas 2D), FreeType (text), libogg + libvorbis (audio).
# Sources: scripts/fetch-deps.sh (pinned commits) into MVMZ_DEPS_SRC. Licences: THIRD_PARTY_NOTICES.md.
# default: the scripts' own (the MVMZ_DEPS_SRC environment variable, else ~/ps4/src/mvmz-deps)
if(DEFINED ENV{MVMZ_DEPS_SRC})
  set(_mvmz_deps_default "$ENV{MVMZ_DEPS_SRC}")
else()
  set(_mvmz_deps_default "$ENV{HOME}/ps4/src/mvmz-deps")
endif()
set(MVMZ_DEPS_SRC "${_mvmz_deps_default}" CACHE PATH "library sources (scripts/fetch-deps.sh)")
foreach(d pixman freetype ogg vorbis)
  if(NOT EXISTS "${MVMZ_DEPS_SRC}/${d}")
    message(FATAL_ERROR "Run scripts/fetch-deps.sh first (no ${MVMZ_DEPS_SRC}/${d})")
  endif()
endforeach()
set(DEPS_GEN ${CMAKE_BINARY_DIR}/deps-gen)

# ---------------------------------------------------------------- pixman 0.42.2
set(PX ${MVMZ_DEPS_SRC}/pixman/pixman)
set(PIXMAN_VERSION_MAJOR 0)
set(PIXMAN_VERSION_MINOR 42)
set(PIXMAN_VERSION_MICRO 2)
configure_file(${PX}/pixman-version.h.in ${DEPS_GEN}/pixman/pixman-version.h)
configure_file(${CMAKE_CURRENT_LIST_DIR}/deps/pixman-config.h ${DEPS_GEN}/pixman/config.h COPYONLY)
add_library(pixman STATIC
  ${PX}/pixman.c ${PX}/pixman-access.c ${PX}/pixman-access-accessors.c ${PX}/pixman-bits-image.c
  ${PX}/pixman-combine32.c ${PX}/pixman-combine-float.c ${PX}/pixman-conical-gradient.c ${PX}/pixman-filter.c
  ${PX}/pixman-x86.c ${PX}/pixman-mips.c ${PX}/pixman-arm.c ${PX}/pixman-ppc.c ${PX}/pixman-edge.c
  ${PX}/pixman-edge-accessors.c ${PX}/pixman-fast-path.c ${PX}/pixman-glyph.c ${PX}/pixman-general.c
  ${PX}/pixman-gradient-walker.c ${PX}/pixman-image.c ${PX}/pixman-implementation.c
  ${PX}/pixman-linear-gradient.c ${PX}/pixman-matrix.c ${PX}/pixman-noop.c ${PX}/pixman-radial-gradient.c
  ${PX}/pixman-region16.c ${PX}/pixman-region32.c ${PX}/pixman-solid-fill.c ${PX}/pixman-timer.c
  ${PX}/pixman-trap.c ${PX}/pixman-utils.c ${PX}/pixman-sse2.c ${PX}/pixman-ssse3.c)
set_source_files_properties(${PX}/pixman-sse2.c PROPERTIES COMPILE_OPTIONS "-msse2")
set_source_files_properties(${PX}/pixman-ssse3.c PROPERTIES COMPILE_OPTIONS "-mssse3")
target_include_directories(pixman PUBLIC ${PX} ${DEPS_GEN}/pixman)
target_compile_definitions(pixman PRIVATE HAVE_CONFIG_H)
target_compile_options(pixman PRIVATE -O2 -w)

# ---------------------------------------------------------------- FreeType 2.13.3
# TrueType/OpenType (glyf + CFF), WOFF (FreeType's own zlib copy), stroker, synthetic bold;
# module list in cmake/deps/ftmodule.h.
set(FT ${MVMZ_DEPS_SRC}/freetype)
add_library(freetype STATIC
  ${FT}/src/base/ftsystem.c ${FT}/src/base/ftinit.c ${FT}/src/base/ftdebug.c ${FT}/src/base/ftbase.c
  ${FT}/src/base/ftbbox.c ${FT}/src/base/ftglyph.c ${FT}/src/base/ftstroke.c ${FT}/src/base/ftbitmap.c
  ${FT}/src/base/ftsynth.c ${FT}/src/base/ftmm.c
  ${FT}/src/truetype/truetype.c ${FT}/src/sfnt/sfnt.c ${FT}/src/cff/cff.c ${FT}/src/psaux/psaux.c
  ${FT}/src/pshinter/pshinter.c ${FT}/src/psnames/psnames.c ${FT}/src/smooth/smooth.c
  ${FT}/src/autofit/autofit.c ${FT}/src/gzip/ftgzip.c)
target_include_directories(freetype PUBLIC ${FT}/include)
target_include_directories(freetype PRIVATE ${CMAKE_CURRENT_LIST_DIR}/deps)
target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY "FT_CONFIG_MODULES_H=<ftmodule.h>")
target_compile_options(freetype PRIVATE -O2 -w)

# ---------------------------------------------------------------- libogg 1.3.5, libvorbis 1.3.7 (decoder)
set(OGG ${MVMZ_DEPS_SRC}/ogg)
set(INCLUDE_INTTYPES_H 1)
set(INCLUDE_STDINT_H 1)
set(INCLUDE_SYS_TYPES_H 1)
set(SIZE16 int16_t)
set(USIZE16 uint16_t)
set(SIZE32 int32_t)
set(USIZE32 uint32_t)
set(SIZE64 int64_t)
set(USIZE64 uint64_t)
configure_file(${OGG}/include/ogg/config_types.h.in ${DEPS_GEN}/ogg/ogg/config_types.h @ONLY)
add_library(ogg STATIC ${OGG}/src/bitwise.c ${OGG}/src/framing.c)
target_include_directories(ogg PUBLIC ${OGG}/include ${DEPS_GEN}/ogg)
target_compile_options(ogg PRIVATE -O2 -w)
set(VB ${MVMZ_DEPS_SRC}/vorbis/lib)
add_library(vorbis STATIC
  ${VB}/mdct.c ${VB}/smallft.c ${VB}/block.c ${VB}/envelope.c ${VB}/window.c ${VB}/lsp.c ${VB}/lpc.c
  ${VB}/analysis.c ${VB}/synthesis.c ${VB}/psy.c ${VB}/info.c ${VB}/floor1.c ${VB}/floor0.c ${VB}/res0.c
  ${VB}/mapping0.c ${VB}/registry.c ${VB}/codebook.c ${VB}/sharedbook.c ${VB}/lookup.c ${VB}/bitrate.c
  ${VB}/vorbisfile.c)
target_include_directories(vorbis PUBLIC ${MVMZ_DEPS_SRC}/vorbis/include PRIVATE ${VB})
target_link_libraries(vorbis PUBLIC ogg)
target_compile_options(vorbis PRIVATE -O2 -w)

# ---------------------------------------------------------------- mimalloc 3.7.2 (PS4)
# The PS4's one allocator (docs/JSC-STUDY.md §13): the toolchain's malloc is Sony's mspace with one
# lock for the process, which serialises every thread that allocates (malloc test: 2.3 M ops/s on
# one thread, 0.5 on four). mimalloc defines malloc, free, calloc, realloc, memalign, aligned_alloc,
# posix_memalign, valloc, malloc_usable_size and the rest (alloc-override.c), so the libc's
# allocator objects are never linked (checked after each PS4 link: cmake/check-allocator.sh).
# Patches: patches/mimalloc (applied by scripts/fetch-deps.sh).
if(PS4)
  if(NOT EXISTS "${MVMZ_DEPS_SRC}/mimalloc")
    message(FATAL_ERROR "Run scripts/fetch-deps.sh first (no ${MVMZ_DEPS_SRC}/mimalloc)")
  endif()
  set(MI ${MVMZ_DEPS_SRC}/mimalloc)
  add_library(mimalloc OBJECT ${MI}/src/static.c)
  target_include_directories(mimalloc PUBLIC ${MI}/include)
  # MI_NO_CXX_NEW_HANDLER: no weak reference to std::get_new_handler (create-fself refuses unresolved
  # imports); C++ operator new is libc++abi's, which calls malloc and runs the new-handler itself
  target_compile_definitions(mimalloc PRIVATE MI_MALLOC_OVERRIDE=1 MI_DEBUG=0 NDEBUG=1 MI_NO_CXX_NEW_HANDLER=1
    # arenas of 128 MB (in KiB), not 1 GiB: plain mmap address space is the scarce thing on the
    # PS4 (run B: refused, EINVAL, after ~1.7 GB mapped in all)
    MI_DEFAULT_ARENA_RESERVE=131072L)
  # initial-exec: the allocator lives in the executable, so its thread-locals need no __tls_get_addr
  target_compile_options(mimalloc PRIVATE -O2 -fvisibility=hidden -ftls-model=initial-exec -fno-builtin-malloc -w)
endif()
