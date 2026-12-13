// PS4 memory figures from the kernel, not guesses (docs/JSC-STUDY.md §13, criterion d):
//   mvmz_ps4_mem_budget  what the process may use: flexible memory still available, the direct
//                        memory size and its largest free block, the page size; and what is mapped
//                        now (sceKernelVirtualQuery over the whole address space, by kind and name)
//   mvmz_ps4_mem_line    one STATS line: resident set (now, peak), flexible memory in use against
//                        what was available at start (now, peak), mapped memory by kind
//   mvmz_ps4_mem_probe   how the kernel hands out memory, for the allocator (launch.txt mem-probe):
//                        mmap flags, reserve then commit, madvise, page size, what each costs in
//                        flexible memory and resident set
//   mvmz_ps4_mem_limit   how much the process really gets (launch.txt mem-limit): maps and touches
//                        memory until the kernel refuses, logging each step
// Run A showed the kernel's "flexible memory available" (255 MB) does not move when the process
// maps and touches anonymous memory: malloc's and mmap's memory is not charged to it. So the
// figures here also come from the system's page counters (sysctl vm.stats) and from mincore (the
// pages of each mapping resident now).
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

// in libkernel; OpenOrbis's headers do not declare it
int sysctlbyname(const char *name, void *old, size_t *oldlen, const void *new_, size_t newlen);
int sysctl(const int *mib, unsigned int n, void *old, size_t *oldlen, const void *new_, size_t newlen);

// A sysctl number (4 or 8 bytes); -1 if the console does not answer
static long long sysctl_num(const char *name)
{
    unsigned char b[8] = {0};
    size_t n = sizeof b;
    if (sysctlbyname(name, b, &n, NULL, 0) != 0)
        return -1;
    if (n == 4) {
        uint32_t v;
        memcpy(&v, b, 4);
        return v;
    }
    if (n == 8) {
        uint64_t v;
        memcpy(&v, b, 8);
        return (long long)v;
    }
    return -1;
}

// The system's free memory in bytes (free + cache pages, FreeBSD's "available without paging"),
// -1 if unknown
static long long sys_free(void)
{
    static long long psz;
    if (!psz)
        psz = sysctl_num("vm.stats.vm.v_page_size");
    long long fr = sysctl_num("vm.stats.vm.v_free_count"), ca = sysctl_num("vm.stats.vm.v_cache_count");
    if (psz <= 0 || fr < 0)
        return -1;
    return (fr + (ca > 0 ? ca : 0)) * psz;
}

// OpenOrbis declares this one with values for the two out-parameters
typedef int32_t (*avail_direct_fn)(off_t start, off_t end, size_t align, off_t *phys_out, size_t *size_out);

static size_t g_flex_start;   // flexible memory available when first asked
static size_t g_flex_min = SIZE_MAX;
static long g_rss_peak_kb;
static long long g_sys_free_start = -1, g_sys_free_min = -1;   // the system's free memory
static double g_res_now, g_res_peak;                            // resident (mincore), not direct memory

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
    double resident;   // mincore, all but direct memory
    double exec, exec_largest, exec_resident;   // executable mappings (JSC's JIT pool), flexible or not
    int exec_flexible;                          // how many of them the kernel calls flexible
    int want_resident;
    int n;
    struct {
        char name[32];
        double bytes;
    } top[6];
} Walk;

// mincore's unit: 4 KB or the 16 KB page (found once: how many entries a 64 KB touched mapping fills)
static size_t g_mc_unit;
static pthread_mutex_t g_mc_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned char g_mc_vec[65536];

static size_t mc_unit(void)
{
    if (g_mc_unit)
        return g_mc_unit;
    g_mc_unit = (size_t)getpagesize();
    char *p = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p != MAP_FAILED) {
        memset(p, 1, 65536);
        unsigned char v[16];
        memset(v, 0xee, sizeof v);
        if (mincore(p, 65536, v) == 0) {
            int n = 0;
            for (int i = 0; i < 16; i++)
                n += v[i] != 0xee;
            g_mc_unit = n >= 16 ? 4096 : (size_t)getpagesize();
        }
        munmap(p, 65536);
    }
    return g_mc_unit;
}

// Bytes of [a, a+len) resident now
static double resident_in(const char *a, size_t len)
{
    size_t unit = mc_unit(), chunk = sizeof g_mc_vec * unit;
    double r = 0;
    pthread_mutex_lock(&g_mc_lock);
    for (size_t o = 0; o < len; o += chunk) {
        size_t l = len - o < chunk ? len - o : chunk;
        if (mincore((void *)(a + o), l, g_mc_vec) != 0)
            continue;
        for (size_t i = 0, n = (l + unit - 1) / unit; i < n; i++)
            if (g_mc_vec[i] & 1)
                r += (double)unit;
    }
    pthread_mutex_unlock(&g_mc_lock);
    return r;
}

static void walk(Walk *w, int want_resident)
{
    memset(w, 0, sizeof *w);
    w->want_resident = want_resident;
    OrbisKernelVirtualQueryInfo q;
    const char *addr = NULL;
    while (w->n < 100000) {
        memset(&q, 0, sizeof q);
        if (sceKernelVirtualQuery(addr, 1 /* find next */, &q, sizeof q) != 0)
            break;
        double len = (double)((const char *)q.end_addr - (const char *)q.start_addr);
        double res = 0;
        if (!q.isDirectMemory && w->want_resident) {
            res = resident_in((const char *)q.start_addr, (size_t)len);
            w->resident += res;
        }
        // executable, not the program's own code or a system module's: JSC's JIT pool
        if ((q.prot & PROT_EXEC) && !q.isDirectMemory && strcmp(q.name, "executable") && !strstr(q.name, "prx")) {
            w->exec += len;
            w->exec_resident += res;
            w->exec_flexible += q.isFlexibleMemory;
            if (len > w->exec_largest)
                w->exec_largest = len;
        }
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
    walk(&w, 1);
    mvmz_log("mem: %s: resident now %.1f MB (not direct memory)", what, w.resident / MB);
    if (w.exec > 0)
        mvmz_log("mem: %s: executable mappings (JIT) %.1f MB, largest %.1f MB, %.1f MB resident, %d flexible", what,
                 w.exec / MB, w.exec_largest / MB, w.exec_resident / MB, w.exec_flexible);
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
    for (int i = 0;; i++) {
        mvmz_ps4_mem_sample();
        if (i & 1) {   // the resident set every 200 ms (a walk with mincore costs more)
            Walk w;
            walk(&w, 1);
            g_res_now = w.resident;
            if (w.resident > g_res_peak)
                g_res_peak = w.resident;
        }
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
    long long psz = sysctl_num("vm.stats.vm.v_page_size");
    mvmz_log("mem: %s: system (sysctl): hw.physmem %.1f MB, hw.usermem %.1f MB, hw.realmem %.1f MB; pages of %lld:"
             " total %lld, free %lld, cache %lld, inactive %lld, active %lld, wired %lld; mincore unit %zu",
             who, sysctl_num("hw.physmem") / MB, sysctl_num("hw.usermem") / MB, sysctl_num("hw.realmem") / MB, psz,
             sysctl_num("vm.stats.vm.v_page_count"), sysctl_num("vm.stats.vm.v_free_count"),
             sysctl_num("vm.stats.vm.v_cache_count"), sysctl_num("vm.stats.vm.v_inactive_count"),
             sysctl_num("vm.stats.vm.v_active_count"), sysctl_num("vm.stats.vm.v_wire_count"), mc_unit());
    {   // run B: every name gave -1; why (errno), and does the numeric form answer?
        unsigned char b[8] = {0};
        size_t n = sizeof b;
        int rc = sysctlbyname("hw.physmem", b, &n, NULL, 0);
        int e = errno;
        int mib[2] = {6 /* CTL_HW */, 5 /* HW_PHYSMEM */};
        unsigned char b2[8] = {0};
        size_t n2 = sizeof b2;
        int rc2 = sysctl(mib, 2, b2, &n2, NULL, 0);
        uint64_t v = 0;
        memcpy(&v, b2, n2 == 8 ? 8 : 4);
        mvmz_log("mem: %s: sysctlbyname(hw.physmem) rc %d errno %d; sysctl {CTL_HW, HW_PHYSMEM} rc %d errno %d,"
                 " %zu bytes, %.1f MB", who, rc, rc ? e : 0, rc2, rc2 ? errno : 0, n2, (double)v / MB);
    }
    long long sf = sys_free();
    if (g_sys_free_start < 0)
        g_sys_free_start = sf;
    mvmz_log("mem: %s: system free memory %.1f MB", who, sf / MB);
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
    long long sf = sys_free();
    if (sf >= 0 && (g_sys_free_min < 0 || sf < g_sys_free_min))
        g_sys_free_min = sf;
}

void mvmz_ps4_mem_line(const char *prefix)
{
    mvmz_ps4_mem_sample();
    size_t f = flex_avail();
    Walk w;
    walk(&w, 0);   // no mincore here: this runs on the game thread; the sampler's figure instead
    mvmz_log("%sresident now %.1f MB, peak %.1f MB (mincore, every 200 ms, not direct memory) | system free %.1f MB"
             " now, %.1f MB lowest, %.1f MB at start", prefix, g_res_now / MB, g_res_peak / MB, sys_free() / MB,
             g_sys_free_min / MB, g_sys_free_start / MB);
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

static const char *g_probe_p;   // the range under test: its resident bytes after each step
static size_t g_probe_len;

static void step(const char *what, int rc, size_t f0)
{
    int e = errno;
    long peak;
    rss_kb(&peak);
    size_t f = flex_avail();
    double r = g_probe_p ? resident_in(g_probe_p, g_probe_len) : 0;
    mvmz_log("mem-probe: %-46s rc %d errno %d | flexible %+.1f MB | range resident %.1f MB | system free %.1f MB"
             " | peak resident %.1f MB", what, rc, rc ? e : 0, ((double)f0 - (double)f) / MB, r / MB, sys_free() / MB,
             peak / 1024.0);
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
    if (p != MAP_FAILED)
        g_probe_p = p, g_probe_len = M64;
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
        int rc = munmap(p, M64);
        g_probe_p = NULL;
        step("munmap all", rc, f0);
    }

    // 2. reserve (no access), then commit a part: mimalloc's arenas
    f0 = flex_avail();
    char *q = mmap(NULL, M256, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (q != MAP_FAILED)
        g_probe_p = q, g_probe_len = M256;
    step("mmap 256 MB PROT_NONE (reserve)", q == MAP_FAILED, f0);
    if (q != MAP_FAILED) {
        int rc = mprotect(q, 16u << 20, PROT_READ | PROT_WRITE);
        step("mprotect 16 MB read/write (commit)", rc, f0);
        if (!rc) {
            touch(q, 16u << 20, page);
            step("touch the 16 MB", 0, f0);
        }
        // and give it back while keeping the reservation, as mimalloc's purge does
        step("madvise MADV_FREE the 16 MB", madvise(q, 16u << 20, MADV_FREE), f0);
        touch(q, 16u << 20, page);
        step("touch again", 0, f0);
        step("madvise MADV_DONTNEED the 16 MB", madvise(q, 16u << 20, MADV_DONTNEED), f0);
        int rc2 = munmap(q, M256);
        g_probe_p = NULL;
        step("munmap 256 MB", rc2, f0);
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
    // (4 GB was refused with EINVAL in run A: where is the limit?)
    f0 = flex_avail();
    for (unsigned gb = 1; gb <= 4; gb++) {
        void *big = mmap(NULL, (size_t)gb << 30, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
        char what[64];
        snprintf(what, sizeof what, "mmap %u GB PROT_NONE", gb);
        step(what, big == MAP_FAILED, f0);
        if (big != MAP_FAILED)
            munmap(big, (size_t)gb << 30);
    }
    mvmz_log("mem-probe: done");
}

// ---------------------------------------------------------------------------------- limit

// How much the process really gets: map and touch 64 MB at a time until mmap refuses (or 8 GB),
// logging each step, then give it all back. If the kernel kills the process instead, the last
// line logged is the answer. Run B: mmap refused with EINVAL after 640 MB (address space, not
// memory), so on a refusal it also tries address hints higher up, to tell the two apart.
// launch.txt mem-limit; run after everything else is logged.
void mvmz_ps4_mem_limit(void)
{
    enum { STEP = 64 << 20, MAX = 128 };   // 128 x 64 MB = 8 GB
    static char *blocks[MAX];
    const size_t page = (size_t)getpagesize();
    int n = 0, hint_i = 0;
    char *hint = NULL;
    static const unsigned long long hints[] = {0x1000000000ull, 0x4000000000ull, 0x10000000000ull,
                                               0x40000000000ull, 0x7e0000000000ull};
    mvmz_log("mem-limit: start: flexible available %.1f MB", flex_avail() / MB);
    while (n < MAX) {
        char *p = mmap(hint, STEP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (p == MAP_FAILED) {
            int e = errno;
            if (hint_i < (int)(sizeof hints / sizeof hints[0])) {
                hint = (char *)(uintptr_t)hints[hint_i++];
                mvmz_log("mem-limit: mmap refused after %d MB (errno %d); trying at hint %p", n * 64, e, (void *)hint);
                continue;
            }
            mvmz_log("mem-limit: mmap refused after %d MB: errno %d (all hints tried)", n * 64, e);
            break;
        }
        touch(p, STEP, page);
        blocks[n++] = p;
        if (hint)
            hint = p + STEP;   // keep going where the hint landed
        long peak;
        rss_kb(&peak);
        mvmz_log("mem-limit: %5d MB mapped and touched (at %p) | flexible available %.1f MB | peak resident %.1f MB",
                 n * 64, (void *)p, flex_avail() / MB, peak / 1024.0);
    }
    for (int i = 0; i < n; i++)
        munmap(blocks[i], STEP);
    mvmz_log("mem-limit: gave back %d MB", n * 64);
}
