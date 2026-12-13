#!/bin/sh
# scripts/build-jsc.sh: compiler driver for autotools builds (ICU) for the PS4. Compiles with the OpenOrbis
# clang and the flags of ps4-toolchain.cmake (C++: libc++ 18 from MVMZ_LIBCXX); links like
# OpenOrbis' ps4.cmake (ld.lld, crt1/crti/crtn, libkernel, musl). Called as ps4-c++.sh for C++.
OO=${OPENORBIS:-/opt/pacbrew/ps4/openorbis}
X=${MVMZ_LIBCXX:?MVMZ_LIBCXX (libc++ 18 install dir)}
F="--target=x86_64-pc-freebsd12-elf --sysroot=$OO -D__PS4__ -D__OPENORBIS__ -D__ORBIS__ -DPS4 -D__BSD_VISIBLE -D_BSD_SOURCE -U__FreeBSD__ -fPIC -funwind-tables -ffile-prefix-map=$HOME=/build"
case "$0" in
  *c++*) DRV="$OO/bin/clang++"; F="$F -D_GNU_SOURCE -nostdinc++ -isystem $X/include/c++/v1 -isystem $X/include/oo-overlay -isystem $OO/include"; CXX=1 ;;
  *)     DRV="$OO/bin/clang"; F="$F -isystem $OO/include"; CXX= ;;
esac
link=1
for a in "$@"; do case "$a" in -c|-E|-S|-M|-MM) link= ;; esac; done
if [ -z "$link" ]; then exec "$DRV" $F "$@"; fi
# link: objects/sources/libraries from the arguments; compile any source first
objs= out=a.out tmp=
while [ $# -gt 0 ]; do
  case "$1" in
    -o) out=$2; shift ;;
    *.c|*.cc|*.cpp|*.cxx|*.C) o=$(mktemp /tmp/ps4cc.XXXXXX.o); tmp="$tmp $o"; "$DRV" $F -c "$1" -o "$o" || exit 1; objs="$objs $o" ;;
    *.o|*.a|*.ao|-l*|-L*) objs="$objs $1" ;;
    *) ;;   # compile-only flags (-O2, -D..., -std=...) do not concern the link
  esac
  shift
done
L="$OO/lib/crt1.o $OO/lib/crti.o $objs"
[ -n "$CXX" ] && L="$L $X/lib/libc++.a $X/lib/libc++abi.a -lunwind"
"$OO/bin/ld.lld" -o "$out" -m elf_x86_64 -pie --eh-frame-hdr --script "$OO/link.x" -L"$OO/lib" -L"$OO/usr/lib" \
  -u __cxa_thread_atexit_impl --start-group $L -lpthread -lm -lkernel -lc -lclang_rt.builtins-x86_64 -lSceLibcInternal \
  "$OO/lib/crtn.o" --end-group
rc=$?
[ -n "$tmp" ] && rm -f $tmp
exit $rc
