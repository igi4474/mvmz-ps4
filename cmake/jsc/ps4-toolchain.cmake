# JavaScriptCore on the PS4 (scripts/build-jsc.sh): CMake toolchain with the OpenOrbis clang and
# sysroot, without OpenOrbis' libc++ 12 headers (WebKit needs C++23: libc++ 18 is built by
# scripts/build-jsc.sh and found through MVMZ_LIBCXX). Compile flags as cmake/ps4.cmake of the OpenOrbis toolchain.
set(OO $ENV{OPENORBIS})
if (NOT OO)
    set(OO /opt/pacbrew/ps4/openorbis)
endif ()
set(CMAKE_SYSTEM_NAME FreeBSD)
set(CMAKE_SYSTEM_VERSION 12)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(PS4 TRUE)   # as OpenOrbis' ps4.cmake; WebKit patches test it
set(CMAKE_C_COMPILER ${OO}/bin/clang)
set(CMAKE_CXX_COMPILER ${OO}/bin/clang++)
set(CMAKE_ASM_COMPILER ${OO}/bin/clang)
set(CMAKE_AR ${OO}/bin/llvm-ar CACHE FILEPATH "")
set(CMAKE_RANLIB ${OO}/bin/llvm-ranlib CACHE FILEPATH "")
set(CMAKE_C_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_ASM_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_SYSROOT ${OO})
set(_f "-D__PS4__ -D__OPENORBIS__ -D__ORBIS__ -DPS4 -D__BSD_VISIBLE -D_BSD_SOURCE -U__FreeBSD__ -fPIC -funwind-tables -ffile-prefix-map=$ENV{HOME}=/build")
set(CMAKE_C_FLAGS_INIT "${_f} -isystem ${OO}/include")
set(CMAKE_ASM_FLAGS_INIT "${_f}")
# C++: libc++ 18 (MVMZ_LIBCXX, once built), then the overlay with OpenOrbis' math.h patched for it
# (MVMZ_PS4_OVERLAY, made by scripts/build-jsc.sh), then the sysroot
set(_cxx "${_f} -D_GNU_SOURCE -nostdinc++")
if (DEFINED ENV{MVMZ_LIBCXX})
    string(APPEND _cxx " -isystem $ENV{MVMZ_LIBCXX}/include/c++/v1 -isystem $ENV{MVMZ_LIBCXX}/include/oo-overlay")
elseif (DEFINED ENV{MVMZ_PS4_OVERLAY})
    string(APPEND _cxx " -isystem $ENV{MVMZ_PS4_OVERLAY}")
endif ()
set(CMAKE_CXX_FLAGS_INIT "${_cxx} -isystem ${OO}/include")
# The triple says FreeBSD but the libc is musl, and no OpenOrbis header tests __FreeBSD__: left
# undefined everywhere, so libc++ (which undefines it for __PS4__ too) and WebKit (OS(UNIX), musl)
# agree in every file.
# Configure checks compile only; executables (JSC's LLInt extractors) link as OpenOrbis' ps4.cmake
# links them, with libc++ 18.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_LINKER ${OO}/bin/ld.lld CACHE FILEPATH "")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-m elf_x86_64 -pie --eh-frame-hdr --script ${OO}/link.x -L${OO}/lib -L${OO}/usr/lib -u __cxa_thread_atexit_impl")
set(_libs "-lunwind -lpthread -lm -lkernel -lc -lclang_rt.builtins-x86_64 -lSceLibcInternal")
if (DEFINED ENV{MVMZ_LIBCXX})
    set(_libs "$ENV{MVMZ_LIBCXX}/lib/libc++.a $ENV{MVMZ_LIBCXX}/lib/libc++abi.a ${_libs}")
endif ()
foreach (lang C CXX)
    set(CMAKE_${lang}_LINK_EXECUTABLE "<CMAKE_LINKER> -o <TARGET> <LINK_FLAGS> <CMAKE_${lang}_LINK_FLAGS> --start-group ${OO}/lib/crt1.o ${OO}/lib/crti.o <OBJECTS> <LINK_LIBRARIES> ${_libs} ${OO}/lib/crtn.o --end-group")
endforeach ()
set(CMAKE_FIND_ROOT_PATH ${OO} ${OO}/usr)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
