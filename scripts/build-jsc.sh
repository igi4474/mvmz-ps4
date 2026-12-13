#!/usr/bin/env bash
# Builds JavaScriptCore (WebKit's JSCOnly port, static, all JIT tiers) from the sources that
# `scripts/fetch-deps.sh --jsc` fetched, with our patches applied (patches/webkit, patches/libcxx).
#   scripts/build-jsc.sh ps4   libc++ 18 + libc++abi (the OpenOrbis one is libc++ 12; WebKit needs
#                              C++23), ICU 78.3 with formatting and trimmed data (cmake/jsc/icu-filter.json),
#                              then JSC with the OpenOrbis clang; into build-jsc-ps4/
#   scripts/build-jsc.sh pc    JSC with the system clang and ICU (the PC JSC trial); into build-jsc-pc/
# Each part is rebuilt only when its inputs change (a stamp file: its pin in fetch-deps.sh, its
# patches and toolchain files, the function here that builds it).
# Host tools: cmake, ninja, clang, python3, perl, ruby (WebKit's offlineasm; RUBY=<path> if not in
# PATH). The results are what CMake's -DMVMZ_JSC_DIR, -DMVMZ_LIBCXX and -DMVMZ_ICU take
# (scripts/build-ps4.sh --jsc passes them).
set -euo pipefail
TARGET=${1:?ps4 or pc}
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}"
[ -d "$SRC" ] && SRC="$(cd "$SRC" && pwd)"
B="${MVMZ_JSC_BUILD:-$HERE/build-jsc-$TARGET}"
J="$HERE/cmake/jsc"
OO="${OPENORBIS:-/opt/pacbrew/ps4/openorbis}"
RUBY="${RUBY:-$(command -v ruby || true)}"
[ -x "$RUBY" ] || { echo "build-jsc: ruby not found (set RUBY=<path to ruby>)" >&2; exit 1; }
for d in webkit llvm-project icu-78.3; do
  [ -e "$SRC/$d" ] || { echo "build-jsc: $SRC/$d missing: run scripts/fetch-deps.sh --jsc" >&2; exit 1; }
done
mkdir -p "$B"
NPROC=$(nproc)

# up_to_date <part> <inputs...>: true (nothing to do) if nothing it is built from changed since its
# last build: the input files, its pin line in fetch-deps.sh, the build_<part> function, the options
stamp_key() {
  local part=$1; shift
  { cat "$@"; command grep -E "^(get|get_sparse|fetch_file) +(webkit|llvm-project|icu4c)" "$HERE/scripts/fetch-deps.sh"
    declare -f "build_$part"; echo "${jsc_options[*]} $SRC"; } | sha256sum | cut -c1-64
}
up_to_date() { local f="$B/$1.stamp"; [ -f "$f" ] && [ "$(cat "$f")" = "$(stamp_key "$@")" ]; }
mark_done() { stamp_key "$@" > "$B/$1.stamp"; }

# ---------------------------------------------------------------- libc++ 18 (PS4)
build_libcxx() {
  local P="$B/libcxx" W="$B/libcxx-build"
  local inputs=("$HERE"/patches/libcxx/*.patch "$J/ps4-toolchain.cmake")
  if up_to_date libcxx "${inputs[@]}"; then echo "libc++: up to date"; return; fi
  rm -rf "$P" "$W"; mkdir -p "$P/include/oo-overlay"
  # OpenOrbis' math.h declares C++ overloads of isinf, isnan... for its libc++ 12; libc++ 18 has
  # its own. A patched copy in an overlay folder (searched before the sysroot) keeps the C macros.
  python3 - "$OO/include/math.h" "$P/include/oo-overlay/math.h" <<'PY'
import sys
s = open(sys.argv[1]).read()
old = '#ifdef __cplusplus\n\n#define _fpclassify(x)'
assert s.count(old) == 1, 'OpenOrbis math.h changed'
open(sys.argv[2], 'w').write(s.replace(old, '#if defined(__cplusplus) && !defined(_LIBCPP_VERSION)\n\n#define _fpclassify(x)'))
PY
  MVMZ_PS4_OVERLAY="$P/include/oo-overlay" cmake -S "$SRC/llvm-project/runtimes" -B "$W" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$J/ps4-toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" \
    -DLLVM_ENABLE_RUNTIMES="libcxx;libcxxabi" \
    -DLIBCXX_HAS_MUSL_LIBC=ON -DLIBCXX_ENABLE_SHARED=OFF -DLIBCXX_ENABLE_STATIC=ON \
    -DLIBCXX_ENABLE_LOCALIZATION=ON -DLIBCXX_ENABLE_FILESYSTEM=ON -DLIBCXX_INCLUDE_BENCHMARKS=OFF \
    -DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXX_ENABLE_ABI_LINKER_SCRIPT=OFF -DLIBCXX_CXX_ABI=libcxxabi \
    -DLIBCXX_ENABLE_STATIC_ABI_LIBRARY=ON -DLIBCXX_HAS_PTHREAD_API=ON \
    -DLIBCXXABI_ENABLE_SHARED=OFF -DLIBCXXABI_ENABLE_STATIC=ON -DLIBCXXABI_USE_LLVM_UNWINDER=OFF \
    -DLIBCXXABI_INCLUDE_TESTS=OFF -DLIBCXXABI_HAS_PTHREAD_API=ON > "$B/libcxx-configure.log"
  ninja -C "$W" install-cxx install-cxxabi > "$B/libcxx-build.log"
  mark_done libcxx "${inputs[@]}"
  echo "libc++: $P"
}

# ---------------------------------------------------------------- ICU 78.3 (PS4)
# libunwind 18 from the same LLVM checkout, static, bare-metal mode (frames found through the
# __eh_frame_* symbols OpenOrbis' link.x defines), as the toolchain's own libunwind 12 is built; ours
# is compiled with the prefix map (the toolchain's holds local paths in its assert strings)
build_libunwind() {
  local P="$B/libunwind" W="$B/libunwind-build"
  local inputs=("$J/ps4-toolchain.cmake")
  if up_to_date libunwind "${inputs[@]}"; then echo "libunwind: up to date"; return; fi
  rm -rf "$P" "$W"
  cmake -S "$SRC/llvm-project/runtimes" -B "$W" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$J/ps4-toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" \
    -DLLVM_ENABLE_RUNTIMES=libunwind -DLIBUNWIND_ENABLE_SHARED=OFF -DLIBUNWIND_ENABLE_STATIC=ON \
    -DLIBUNWIND_IS_BAREMETAL=ON -DLIBUNWIND_ENABLE_THREADS=ON -DLIBUNWIND_INCLUDE_TESTS=OFF \
    -DLIBUNWIND_INCLUDE_DOCS=OFF > "$B/libunwind-configure.log"
  ninja -C "$W" install-unwind > "$B/libunwind-build.log"
  mark_done libunwind "${inputs[@]}"
  echo "libunwind: $P"
}

build_icu() {
  local W="$B/icu-build" P="$B/icu" X="$B/libcxx"
  local inputs=("$J/icu-filter.json" "$J/ps4-cc.sh" "$J/ps4-c++.sh" "$B/libcxx.stamp")
  if up_to_date icu "${inputs[@]}"; then echo "ICU: up to date"; return; fi
  rm -rf "$W" "$P"; mkdir -p "$W/src" "$W/host" "$W/ps4"
  tar --no-same-owner -xzf "$SRC/icu-78.3/icu4c-78.3-sources.tgz" -C "$W/src"
  # the data in source form (needed for the filter) replaces the prebuilt data file
  rm -rf "$W/src/icu/source/data"
  python3 -c "import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" \
    "$SRC/icu-78.3/icu4c-78.3-data.zip" "$W/src/icu/source"
  export ICU_DATA_FILTER_FILE="$J/icu-filter.json"
  # a host build first: ICU's data tools for the cross build
  (cd "$W/host" && CC=clang CXX=clang++ "$W/src/icu/source/runConfigureICU" Linux --disable-tests \
     --disable-samples --disable-extras > configure.log && make -j"$NPROC" > make.log)
  (cd "$W/ps4" && MVMZ_LIBCXX="$X" CC="$J/ps4-cc.sh" CXX="$J/ps4-c++.sh" CFLAGS=-O2 CXXFLAGS="-O2 -std=c++17" \
     "$W/src/icu/source/configure" --host=x86_64-pc-freebsd12 --with-cross-build="$W/host" --prefix="$P" \
     --enable-static --disable-shared --disable-tools --disable-tests --disable-samples --disable-extras \
     --disable-dyload --with-data-packaging=static > configure.log && MVMZ_LIBCXX="$X" make -j"$NPROC" > make.log \
     && make install > install.log)
  unset ICU_DATA_FILTER_FILE
  mark_done icu "${inputs[@]}"
  echo "ICU: $P"
}

# ---------------------------------------------------------------- JavaScriptCore
jsc_options=(-DPORT=JSCOnly -DENABLE_STATIC_JSC=ON -DDEVELOPER_MODE=OFF -DCMAKE_BUILD_TYPE=Release
             -DRUBY_EXECUTABLE="$RUBY" -DPERL_EXECUTABLE="$(command -v perl)" -DPython_EXECUTABLE="$(command -v python3)")
build_jsc() {
  local W="$B/jsc"
  local inputs=("$HERE"/patches/webkit/*.patch "$J/ps4-toolchain.cmake" "$J/jit-archive.sh")
  [ "$TARGET" = ps4 ] && inputs+=("$B/icu.stamp")
  if up_to_date jsc "${inputs[@]}"; then echo "JSC: up to date"; return; fi
  # configured for another source folder: start over (CMake refuses to switch)
  if [ -f "$W/CMakeCache.txt" ] && ! command grep -qx "CMAKE_HOME_DIRECTORY:INTERNAL=$SRC/webkit" "$W/CMakeCache.txt"; then
    rm -rf "$W"
  fi
  if [ "$TARGET" = ps4 ]; then
    # system malloc: libpas is enabled only for Linux, Darwin, Windows and the PlayStation port, and
    # mimalloc replaces malloc in the whole program (docs/JSC-STUDY.md §13)
    MVMZ_LIBCXX="$B/libcxx" PATH="$(dirname "$RUBY"):$PATH" cmake -S "$SRC/webkit" -B "$W" -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE="$J/ps4-toolchain.cmake" "${jsc_options[@]}" \
      -DENABLE_REMOTE_INSPECTOR=OFF -DENABLE_RESOURCE_USAGE=OFF -DENABLE_SAMPLING_PROFILER=OFF \
      -DUSE_LIBBACKTRACE=OFF -DENABLE_JOURNALD_LOG=OFF -DUSE_SYSTEM_MALLOC=ON \
      -DICU_INCLUDE_DIR="$B/icu/include" -DICU_UC_LIBRARY_RELEASE="$B/icu/lib/libicuuc.a" \
      -DICU_I18N_LIBRARY_RELEASE="$B/icu/lib/libicui18n.a" -DICU_DATA_LIBRARY_RELEASE="$B/icu/lib/libicudata.a" \
      > "$B/jsc-configure.log"
    MVMZ_LIBCXX="$B/libcxx" PATH="$(dirname "$RUBY"):$PATH" ninja -C "$W" JavaScriptCore JavaScriptCoreJIT > "$B/jsc-build.log"
    "$J/jit-archive.sh" "$W" "$OO/bin/llvm-ar"
  else
    PATH="$(dirname "$RUBY"):$PATH" cmake -S "$SRC/webkit" -B "$W" -G Ninja -DCMAKE_C_COMPILER=clang \
      -DCMAKE_CXX_COMPILER=clang++ "${jsc_options[@]}" > "$B/jsc-configure.log"
    PATH="$(dirname "$RUBY"):$PATH" ninja -C "$W" JavaScriptCore JavaScriptCoreJIT > "$B/jsc-build.log"
    "$J/jit-archive.sh" "$W" ar
  fi
  mark_done jsc "${inputs[@]}"
  echo "JSC: $W"
}

case "$TARGET" in
  ps4) build_libcxx; build_libunwind; build_icu; build_jsc
       echo "cmake: -DMVMZ_JSC_DIR=$B/jsc -DMVMZ_LIBCXX=$B/libcxx -DMVMZ_LIBUNWIND=$B/libunwind -DMVMZ_ICU=$B/icu" ;;
  pc)  build_jsc
       echo "cmake: -DMVMZ_JSC_DIR=$B/jsc" ;;
  *) echo "build-jsc: target is ps4 or pc" >&2; exit 1 ;;
esac
