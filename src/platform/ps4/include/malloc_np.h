/* PS4 build: the compiler targets FreeBSD (so QuickJS's cutils.h looks for FreeBSD's <malloc_np.h>),
 * but the libc is the toolchain's musl, whose <malloc.h> declares malloc_usable_size. ps4compat
 * (src/platform/ps4/compat/malloc_usable_size.c) makes it correct for Sony's allocator. */
#include <malloc.h>
