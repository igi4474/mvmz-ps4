#!/bin/sh
# JSC trial: libc++ and libc++abi 18 for the PS4 (OpenOrbis' libc++ is 12; WebKit needs C++23).
# Configured like OpenOrbis' own: musl libc, pthreads, static. LLVM sources (llvmorg-18.1.3, the
# OpenOrbis clang's version) are fetched outside the repo.
#   spike/jsc/build-libcxx-ps4.sh <llvm-project dir> <build dir> <install dir>
set -e
SRC=${1:?llvm-project}; B=${2:?build dir}; P=${3:?install dir}
mkdir -p "$P"; P=$(cd "$P" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
OO=${OPENORBIS:-/opt/pacbrew/ps4/openorbis}
# libc++ 18 on musl-on-FreeBSD: musl paths, as OpenOrbis did for its libc++ 12
git -C "$SRC" apply --check "$HERE/patches/libcxx-18-ps4.patch" 2>/dev/null && git -C "$SRC" apply "$HERE/patches/libcxx-18-ps4.patch"
# libc++abi's static-init guard: a real thread id (OpenOrbis' SYS_gettid is getpid)
git -C "$SRC" apply --check "$HERE/patches/libcxxabi-18-ps4-threadid.patch" 2>/dev/null && git -C "$SRC" apply "$HERE/patches/libcxxabi-18-ps4-threadid.patch"
# OpenOrbis' math.h declares C++ overloads of isinf, isnan... for its libc++ 12; libc++ 18 has its
# own. A patched copy in an overlay folder (searched before the sysroot) keeps the C macros instead.
mkdir -p "$P/include/oo-overlay"
python3 - "$OO/include/math.h" "$P/include/oo-overlay/math.h" <<'PY'
import sys
s = open(sys.argv[1]).read()
old = '#ifdef __cplusplus\n\n#define _fpclassify(x)'
assert s.count(old) == 1, 'OpenOrbis math.h changed'
open(sys.argv[2], 'w').write(s.replace(old, '#if defined(__cplusplus) && !defined(_LIBCPP_VERSION)\n\n#define _fpclassify(x)'))
PY
export MVMZ_PS4_OVERLAY="$P/include/oo-overlay"
cmake -S "$SRC/runtimes" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$HERE/ps4-toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" \
    -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" \
    -DLIBCXX_HAS_MUSL_LIBC=ON -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXX_ENABLE_STATIC=ON \
    -DLIBCXX_ENABLE_LOCALIZATION=ON -DLIBCXX_ENABLE_FILESYSTEM=ON -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
    -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXX_ENABLE_ABI_LINKER_SCRIPT=OFF -DLIBCXX_CXX_ABI=libcxxabi \
    -DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON -DLIBCXX_HAS_PTHREAD_API=ON \
    -DLIBCXXABI_ENABLE_SHARED=OFF -DLIBCXXABI_ENABLE_STATIC=ON -DLIBCXXABI_USE_LLVM_UNWINDER=OFF \
    -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBCXXABI_HAS_PTHREAD_API=ON
ninja -C "$B" install-cxx install-cxxabi
