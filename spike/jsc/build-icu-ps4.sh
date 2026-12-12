#!/bin/sh
# JSC trial: ICU 4C 78.3 for the PS4, static, with formatting (PacBrew's PS4 ICU is built with
# UCONFIG_NO_FORMATTING, which JSC's Intl needs) and its data cut to root + en + ja (icu-filter.json)
# for the memory criterion. Release archives (sources and data, SHA-512 checked) are fetched outside
# the repo. A host build first provides ICU's data tools for the cross build.
#   spike/jsc/build-icu-ps4.sh <dir with icu4c-78.3-sources.tgz and icu4c-78.3-data.zip> <work dir> <libc++ dir>
set -e
DL=$(cd "${1:?downloads}" && pwd); W=${2:?work dir}; X=${3:?libc++ dir}
mkdir -p "$W"; W=$(cd "$W" && pwd); X=$(cd "$X" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
J=$(nproc)
rm -rf "$W/src" && mkdir -p "$W/src" && tar -xzf "$DL/icu4c-78.3-sources.tgz" -C "$W/src"
# the data in source form (needed for the filter) replaces the prebuilt data file
rm -rf "$W/src/icu/source/data" && python3 -c "import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$DL/icu4c-78.3-data.zip" "$W/src/icu/source"
export ICU_DATA_FILTER_FILE="$HERE/icu-filter.json"
rm -rf "$W/host" && mkdir -p "$W/host"
(cd "$W/host" && CC=clang CXX=clang++ "$W/src/icu/source/runConfigureICU" Linux --disable-tests --disable-samples \
   --disable-extras > configure.log && make -j"$J" > make.log)
rm -rf "$W/ps4" "$W/install" && mkdir -p "$W/ps4"
export MVMZ_LIBCXX="$X"
(cd "$W/ps4" && CC="$HERE/ps4-cc.sh" CXX="$HERE/ps4-c++.sh" CFLAGS=-O2 CXXFLAGS="-O2 -std=c++17" \
   "$W/src/icu/source/configure" --host=x86_64-pc-freebsd12 --with-cross-build="$W/host" --prefix="$W/install" \
   --enable-static --disable-shared --disable-tools --disable-tests --disable-samples --disable-extras \
   --disable-dyload --with-data-packaging=static > configure.log && make -j"$J" > make.log && make install > install.log)
ls -la "$W/install/lib"
