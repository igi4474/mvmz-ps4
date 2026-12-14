#!/bin/sh
# After each PS4 link (docs/JSC-STUDY.md §13): the program has one allocator, mimalloc. Fails the
# build if the link map shows any of the libc's allocator objects (Sony's mspace behind them), if
# the program imports Sony's mspace functions, or if an allocator entry point is not defined in the
# program itself; or if it has prioritised constructors, which the PS4 never runs.
#   cmake/check-allocator.sh <elf> <link map>
set -eu
elf=$1
map=$2
NM=${NM:-nm}
if [ ! -s "$map" ]; then
  echo "check-allocator: no link map at $map" >&2
  exit 1
fi
bad=$(grep -oE "libc\.a\((malloc|lite_malloc|aligned_alloc|posix_memalign|valloc|memalign|malloc_usable_size)\.lo\)" "$map" | sort -u | tr '\n' ' ')
if [ -n "$bad" ]; then
  echo "check-allocator: $elf links the libc allocator: $bad" >&2
  exit 1
fi
syms=$("$NM" "$elf")
if echo "$syms" | grep -qE " U sceLibcMspace"; then
  echo "check-allocator: $elf imports Sony's mspace: $(echo "$syms" | grep -E ' U sceLibcMspace' | tr '\n' ' ')" >&2
  exit 1
fi
for s in malloc free calloc realloc memalign aligned_alloc posix_memalign valloc malloc_usable_size reallocarray; do
  if ! echo "$syms" | grep -qE " [TW] $s\$"; then
    echo "check-allocator: $elf: $s is not defined in the program" >&2
    exit 1
  fi
done
if ! grep -q "static.c.obj):(.text)" "$map"; then
  echo "check-allocator: $elf: mimalloc (static.c) is not in the link map" >&2
  exit 1
fi
# constructors with a priority (.init_array.N, .fini_array.N): the OpenOrbis linker script keeps only
# .init_array and .fini_array, so these would never run (mimalloc's start-up hook was one)
READELF=${READELF:-llvm-readelf}
sections=$("$READELF" -SW "$elf")   # its failure fails the check (set -e), not an empty list
orphans=$(echo "$sections" | grep -oE "\.(init|fini)_array\.[0-9]+" | sort -u | tr '\n' ' ' || true)
if [ -n "$orphans" ]; then
  echo "check-allocator: $elf has constructors the PS4 loader never runs: $orphans" >&2
  exit 1
fi
echo "check-allocator: $(basename "$elf"): mimalloc only"
