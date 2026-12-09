# PS4 compatibility layer (from mkxp-z-ps4)

Copied from mkxp-z-ps4's `compat/` (commit 4ba9acd), unchanged. It fixes mismatches between the
toolchain's musl libc (Linux ABI values) and Sony's libkernel (FreeBSD ABI): clock IDs, signal
numbers and masks, sysconf/rlimit/fcntl values, a tracked cwd with absolute paths for libkernel,
`malloc_usable_size` on Sony's allocator, C11 TSS, `__cxa_thread_atexit_impl`.
Minimal repros and the hardware measurements are in mkxp-z-ps4's docs/NOTES.md.

The final PS4 link redirects the affected functions here with `ld --wrap` (list in
`cmake/ps4.cmake`, `MVMZ_PS4_WRAP`), plus `-u __cxa_thread_atexit_impl`.
