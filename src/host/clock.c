// Clocks. Everything time-related in the runtime comes from the monotonic clock.
// Date.now() = real time read once at startup + monotonic time since then, so it never goes
// backwards (MV's Graphics.render stops drawing forever after a backward step) while dates in
// saves stay correct.
#include "host/clock.h"

#include <time.h>

// PC (Linux/WSL): CLOCK_MONOTONIC is NTP-slewed, and under WSL2 it was measured running ~10% fast
// (docs/NOTES.md); MONOTONIC_RAW follows the hardware counter. PS4: CLOCK_MONOTONIC (FreeBSD ID
// via the ps4compat --wrap).
#if !defined(MVMZ_PS4) && defined(CLOCK_MONOTONIC_RAW)
#define MVMZ_MONO_CLOCK CLOCK_MONOTONIC_RAW
#else
#define MVMZ_MONO_CLOCK CLOCK_MONOTONIC
#endif

static int64_t g_epoch_offset_ms;   // real time (ms since 1970) minus monotonic ms, at startup
static int g_init;

uint64_t mvmz_mono_ns(void)
{
    struct timespec ts;
    clock_gettime(MVMZ_MONO_CLOCK, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

double mvmz_mono_ms(void)
{
    return (double)mvmz_mono_ns() / 1e6;
}

void mvmz_clock_init(void)
{
    struct timespec rt;
    clock_gettime(CLOCK_REALTIME, &rt);
    int64_t real_ms = (int64_t)rt.tv_sec * 1000 + rt.tv_nsec / 1000000;
    g_epoch_offset_ms = real_ms - (int64_t)(mvmz_mono_ns() / 1000000ull);
    g_init = 1;
}

int64_t mvmz_date_now_ms(void)
{
    if (!g_init)
        mvmz_clock_init();
    return g_epoch_offset_ms + (int64_t)(mvmz_mono_ns() / 1000000ull);
}
