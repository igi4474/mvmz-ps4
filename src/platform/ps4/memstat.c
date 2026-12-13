// PS4 memory figures from the kernel, not guesses (docs/JSC-STUDY.md §13, criterion d):
//   mvmz_ps4_mem_budget  what the process may use: flexible memory still available, the direct
//                        memory size and its largest free block, the page size; and what is mapped
//                        now (sceKernelVirtualQuery over the whole address space, by kind and name)
//   mvmz_ps4_mem_line    one STATS line: resident set (now, peak), flexible memory in use against
//                        what was available at start (now, peak), mapped memory by kind
//   mvmz_ps4_mem_probe   how the kernel hands out memory, for the allocator (launch.txt mem-probe):
//                        mmap flags, reserve then commit, madvise, page size, what each costs in
//                        flexible memory and resident set
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <orbis/libkernel.h>

#include "host/log.h"
#include "platform/ps4/ps4.h"

#define MB (1024.0 * 1024.0)

// OpenOrbis declares this one with values for the two out-parameters
typedef int32_t (*avail_direct_fn)(off_t start, off_t end, size_t align, off_t *phys_out, size_t *size_out);

static size_t g_flex_start;   // flexible memory available when first asked
static size_t g_flex_min = SIZE_MAX;
static long g_rss_peak_kb;

static size_t flex_avail(void)
{
    size_t n = 0;
    if (sceKernelAvailableFlexibleMemorySize(&n) != 0)
        return 0;
    return n;
}

// The resident set's high-water mark (KB): getrusage gives no current figure; the mapping walk
// and the flexible memory in use stand for "now".
static void rss_kb(long *peak)
{
    struct rusage ru;
    *peak = getrusage(RUSAGE_SELF, &ru) == 0 ? ru.ru_maxrss : -1;
}

typedef struct {
    double flex, direct, stack, other;      // bytes mapped, by kind
    double flex_committed, other_committed;
    int n;
    struct {
        char name[32];
        double bytes;
    } top[6];
} Walk;

static void walk(Walk *w)
{
    memset(w, 0, sizeof *w);
    OrbisKernelVirtualQueryInfo q;
    const char *addr = NULL;
    while (w->n < 100000) {
        memset(&q, 0, sizeof q);
        if (sceKernelVirtualQuery(addr, 1 /* find next */, &q, sizeof q) != 0)
            break;
        double len = (double)((const char *)q.end_addr - (const char *)q.start_addr);
        if (q.isDirectMemory)
            w->direct += len;
        else if (q.isStack)
            w->stack += len;
        else if (q.isFlexibleMemory) {
            w->flex += len;
            if (q.isCommitted)
                w->flex_committed += len;
        } else {
            w->other += len;
            if (q.isCommitted)
                w->other_committed += len;
        }
        // the largest mappings by name (merged), for the start and peak reports
        char nm[32];
        snprintf(nm, sizeof nm, "%s%s", q.name[0] ? q.name : "(no name)", q.isDirectMemory ? " [direct]" : "");
        int slot = -1;
        for (int i = 0; i < 6; i++)
            if (!strcmp(w->top[i].name, nm)) {
                slot = i;
                break;
            }
        if (slot >= 0)
            w->top[slot].bytes += len;
        else {
            int lo = 0;
            for (int i = 1; i < 6; i++)
                if (w->top[i].bytes < w->top[lo].bytes)
                    lo = i;
            if (len > w->top[lo].bytes) {
                snprintf(w->top[lo].name, sizeof w->top[lo].name, "%s", nm);
                w->top[lo].bytes = len;
            }
        }
        w->n++;
        if ((const char *)q.end_addr <= addr)
            break;
        addr = (const char *)q.end_addr;
    }
}

static void log_walk(const char *what)
{
    Walk w;
    walk(&w);
    mvmz_log("mem: %s: %d mappings: flexible %.1f MB (committed %.1f), direct %.1f MB, stacks %.1f MB, other %.1f MB"
             " (committed %.1f)",
             what, w.n, w.flex / MB, w.flex_committed / MB, w.direct / MB, w.stack / MB, w.other / MB,
             w.other_committed / MB);
    char line[512];
    int o = snprintf(line, sizeof line, "mem: %s: largest by name:", what);
    for (int i = 0; i < 6; i++)
        if (w.top[i].bytes > 0)
            o += snprintf(line + o, sizeof line - (size_t)o, " %s %.1f MB;", w.top[i].name, w.top[i].bytes / MB);
    mvmz_log("%s", line);
}

static void *sampler(void *arg)
{
    (void)arg;
    for (;;) {
        mvmz_ps4_mem_sample();
        usleep(100 * 1000);
    }
    return NULL;
}

void mvmz_ps4_mem_budget(const char *who)
{
    static int started;
    if (!started) {   // the peaks, sampled every 100 ms from now on
        pthread_t t;
        started = pthread_create(&t, NULL, sampler, NULL) == 0;
        if (started)
            pthread_detach(t);
    }
    size_t flex = flex_avail();
    if (!g_flex_start)
        g_flex_start = flex;
    size_t direct = sceKernelGetDirectMemorySize();
    off_t phys = 0;
    size_t largest = 0;
    int rc = ((avail_direct_fn)(void *)sceKernelAvailableDirectMemorySize)(0, (off_t)direct, 0, &phys, &largest);
    long peak;
    rss_kb(&peak);
    mvmz_log("mem: %s: flexible memory available %.1f MB; direct memory %.1f MB, largest free block %.1f MB (rc %#x);"
             " page size %d; PS4 Pro mode %d; peak resident %.1f MB",
             who, flex / MB, direct / MB, largest / MB, rc, getpagesize(), sceKernelIsNeoMode(), peak / 1024.0);
    log_walk(who);
}

void mvmz_ps4_mem_sample(void)
{
    size_t f = flex_avail();
    if (!g_flex_start)
        g_flex_start = f;
    if (f && f < g_flex_min)
        g_flex_min = f;
    long peak;
    rss_kb(&peak);
    if (peak > g_rss_peak_kb)
        g_rss_peak_kb = peak;
}

void mvmz_ps4_mem_line(const char *prefix)
{
    mvmz_ps4_mem_sample();
    size_t f = flex_avail();
    Walk w;
    walk(&w);
    mvmz_log("%sresident peak %.1f MB | flexible in use %.1f MB now, %.1f MB peak, of %.1f MB available at start"
             " | mapped: flexible %.1f MB, direct %.1f MB, other committed %.1f MB",
             prefix, g_rss_peak_kb / 1024.0, (double)(g_flex_start - f) / MB,
             g_flex_min == SIZE_MAX ? 0.0 : (double)(g_flex_start - g_flex_min) / MB, g_flex_start / MB, w.flex / MB,
             w.direct / MB, w.other_committed / MB);
}

void mvmz_ps4_mem_report_peak(const char *who)
{
    mvmz_ps4_mem_line("mem: ");
    log_walk(who);
}

// ---------------------------------------------------------------------------------- probe

static void step(const char *what, int rc, size_t f0)
{
    long peak;
    rss_kb(&peak);
    size_t f = flex_avail();
    mvmz_log("mem-probe: %-46s rc %d errno %d | flexible %+.1f MB | peak resident %.1f MB", what, rc,
             rc ? errno : 0, ((double)f0 - (double)f) / MB, peak / 1024.0);
}

static void touch(char *p, size_t len, size_t page)
{
    for (size_t i = 0; i < len; i += page)
        p[i] = 1;
}

void mvmz_ps4_mem_probe(void)
{
    const size_t page = (size_t)getpagesize(), M64 = 64u << 20, M256 = 256u << 20;
    mvmz_log("mem-probe: getpagesize %zu, sysconf(_SC_PAGESIZE) %ld; flags MAP_ANON %#x MAP_PRIVATE %#x MAP_FIXED %#x"
             " MADV_FREE %d MADV_DONTNEED %d",
             page, sysconf(_SC_PAGESIZE), MAP_ANON, MAP_PRIVATE, MAP_FIXED, MADV_FREE, MADV_DONTNEED);
    size_t f0 = flex_avail();

    // 1. plain anonymous memory, as mimalloc's default: is it charged at map time or on touch?
    char *p = mmap(NULL, M64, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    step("mmap 64 MB read/write", p == MAP_FAILED, f0);
    if (p != MAP_FAILED) {
        mvmz_log("mem-probe:   address %p: 16 KB aligned %d, 2 MB aligned %d", (void *)p, ((uintptr_t)p & 0x3fff) == 0,
                 ((uintptr_t)p & 0x1fffff) == 0);
        touch(p, M64, page);
        step("touch all 64 MB", 0, f0);
        step("madvise MADV_FREE first 16 MB", madvise(p, 16u << 20, MADV_FREE), f0);
        step("madvise MADV_DONTNEED next 16 MB", madvise(p + (16u << 20), 16u << 20, MADV_DONTNEED), f0);
        step("posix_madvise DONTNEED next 16 MB", posix_madvise(p + (32u << 20), 16u << 20, POSIX_MADV_DONTNEED), f0);
        void *r = mmap(p + (48u << 20), 16u << 20, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
        step("remap last 16 MB PROT_NONE (decommit)", r == MAP_FAILED, f0);
        step("mprotect first 16 MB none", mprotect(p, 16u << 20, PROT_NONE), f0);
        // partial unmap at 4 KB: the real granularity
        step("munmap 4 KB inside (granularity)", munmap(p + 4096, 4096), f0);
        step("munmap all", munmap(p, M64), f0);
    }

    // 2. reserve (no access), then commit a part: mimalloc's arenas
    f0 = flex_avail();
    char *q = mmap(NULL, M256, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    step("mmap 256 MB PROT_NONE (reserve)", q == MAP_FAILED, f0);
    if (q != MAP_FAILED) {
        int rc = mprotect(q, 16u << 20, PROT_READ | PROT_WRITE);
        step("mprotect 16 MB read/write (commit)", rc, f0);
        if (!rc) {
            touch(q, 16u << 20, page);
            step("touch the 16 MB", 0, f0);
        }
        step("munmap 256 MB", munmap(q, M256), f0);
    }

    // 3. FreeBSD's alignment flags (mimalloc asks for aligned regions on FreeBSD)
    f0 = flex_avail();
    void *a = mmap(NULL, 4u << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_ALIGNED(22), -1, 0);
    step("mmap 4 MB MAP_ALIGNED(22)", a == MAP_FAILED, f0);
    if (a != MAP_FAILED) {
        mvmz_log("mem-probe:   address %p: 4 MB aligned %d", a, ((uintptr_t)a & 0x3fffff) == 0);
        munmap(a, 4u << 20);
    }
    a = mmap(NULL, 4u << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_ALIGNED_SUPER, -1, 0);
    step("mmap 4 MB MAP_ALIGNED_SUPER", a == MAP_FAILED, f0);
    if (a != MAP_FAILED)
        munmap(a, 4u << 20);

    // 4. a large reservation, as an allocator's address space (no access: should cost nothing)
    f0 = flex_avail();
    void *big = mmap(NULL, 4ull << 30, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    step("mmap 4 GB PROT_NONE", big == MAP_FAILED, f0);
    if (big != MAP_FAILED)
        munmap(big, 4ull << 30);
    mvmz_log("mem-probe: done");
}
