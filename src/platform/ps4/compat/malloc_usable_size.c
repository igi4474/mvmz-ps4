/* PS4 musl's malloc/free/realloc/memalign go to Sony's sceLibcMspace (PS4_FLEXIBLE_MEMORY), but its
 * malloc_usable_size.c was never ported: it reads musl's own chunk header, which mspace blocks
 * don't have, and returns junk (session 5: Ruby's GC ran on nearly every allocation). Define the
 * right one here; libps4compat is linked before libc.a, so musl's version is never pulled in.
 * PacBrew's libSceLibcInternal stub lacks sceLibcMspaceMallocUsableSize, so resolve it at runtime
 * from the loaded libSceLibcInternal.sprx. Returns 0 if that fails (the self-check logs it). */
#include <stddef.h>
#include <string.h>
#include <orbis/libkernel.h>

typedef size_t (*usable_size_fn)(void *);
static usable_size_fn s_usable;
static int s_tried;

static void resolve(void)
{
    OrbisKernelModule handles[256];
    size_t n = 0;
    s_tried = 1;
    if (sceKernelGetModuleList(handles, 256, &n) != 0)
        return;
    for (size_t i = 0; i < n && i < 256; ++i) {
        OrbisKernelModuleInfo info;
        memset(&info, 0, sizeof(info));
        info.size = sizeof(info);
        if (sceKernelGetModuleInfo(handles[i], &info) != 0)
            continue;
        if (strcmp(info.name, "libSceLibcInternal.sprx") == 0) {
            void *fn = NULL;
            if (sceKernelDlsym(handles[i], "sceLibcMspaceMallocUsableSize", &fn) == 0)
                s_usable = (usable_size_fn)fn;
            return;
        }
    }
}

size_t malloc_usable_size(void *ptr)
{
    if (!ptr)
        return 0;
    if (!s_tried)
        resolve();
    return s_usable ? s_usable(ptr) : 0;
}
