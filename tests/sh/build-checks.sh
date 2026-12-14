#!/bin/sh
# The build's link checks (cmake/check-engines.sh, cmake/check-allocator.sh) fail when a tool they
# run fails or a file they read is missing, instead of passing on empty output.
# Prints "RESULT: all N passed".
#   tests/sh/build-checks.sh <source dir>
src=$1
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
n=0
fails=0
expect_fail() {   # name, command...
  name=$1
  shift
  n=$((n + 1))
  if "$@" > "$t/out" 2>&1; then
    echo "FAIL $name: passed"
    fails=$((fails + 1))
  else
    echo "ok $name"
  fi
}
expect_pass() {
  name=$1
  shift
  n=$((n + 1))
  if "$@" > "$t/out" 2>&1; then
    echo "ok $name"
  else
    echo "FAIL $name: $(cat "$t/out")"
    fails=$((fails + 1))
  fi
}
# a stand-in nm that lists every allocator entry point, and a link map with mimalloc in it
cat > "$t/nm" <<'NM'
#!/bin/sh
for s in malloc free calloc realloc memalign aligned_alloc posix_memalign valloc malloc_usable_size reallocarray; do
  echo "0000000000001000 T $s"
done
NM
chmod +x "$t/nm"
echo "x/static.c.obj):(.text)" > "$t/map"
: > "$t/elf"
cat > "$t/readelf" <<'RE'
#!/bin/sh
echo "  [ 1] .text PROGBITS"
RE
chmod +x "$t/readelf"
expect_pass "allocator: all good" env NM="$t/nm" READELF="$t/readelf" sh "$src/cmake/check-allocator.sh" "$t/elf" "$t/map"
expect_fail "allocator: readelf fails" env NM="$t/nm" READELF=false sh "$src/cmake/check-allocator.sh" "$t/elf" "$t/map"
expect_fail "allocator: no link map" env NM="$t/nm" READELF="$t/readelf" sh "$src/cmake/check-allocator.sh" "$t/elf" "$t/nomap"
expect_fail "allocator: nm fails" env NM=false READELF="$t/readelf" sh "$src/cmake/check-allocator.sh" "$t/elf" "$t/map"

# check-engines: two archives of real objects (cc is the host compiler)
printf 'int qjs_only(void){return 1;}\n' > "$t/a.c"
printf 'int jsc_only(void){return 2;}\n' > "$t/b.c"
printf 'int qjs_only(void){return 3;}\n' > "$t/c.c"
cc -c "$t/a.c" -o "$t/a.o" && cc -c "$t/b.c" -o "$t/b.o" && cc -c "$t/c.c" -o "$t/c.o" && ar rc "$t/a.a" "$t/a.o"
expect_pass "engines: no overlap" sh "$src/cmake/check-engines.sh" "$t/a.a" "$t/b.o"
expect_fail "engines: overlap" sh "$src/cmake/check-engines.sh" "$t/a.a" "$t/c.o"
expect_fail "engines: missing archive" sh "$src/cmake/check-engines.sh" "$t/none.a" "$t/b.o"
expect_fail "engines: missing object" sh "$src/cmake/check-engines.sh" "$t/a.a" "$t/none.o"
expect_fail "engines: nm fails" env NM=false sh "$src/cmake/check-engines.sh" "$t/a.a" "$t/c.o"
if [ "$fails" -ne 0 ]; then
  echo "RESULT: $fails of $n failed"
  exit 1
fi
echo "RESULT: all $n passed"
