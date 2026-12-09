/* PS4: translate Linux clock IDs to FreeBSD clock IDs.
 *
 * musl's <time.h> uses Linux values (CLOCK_MONOTONIC = 1), but clock_gettime, clock_getres and
 * pthread_condattr_setclock come from Sony's libkernel, which is FreeBSD: 1 = CLOCK_VIRTUAL (user CPU
 * time), 4 = CLOCK_MONOTONIC. Measured on hardware (rubytest run 2): clock_gettime(1) = 0.001 s,
 * std::chrono::steady_clock frozen during sleeps, and a condvar with setclock(1) never timing out.
 *
 * Everything that uses these is a static archive linked into the eboot (musl libc.a, libc++.a,
 * Ruby, ...), so the final link redirects them here with ld --wrap (flags in ps4compat.pc).
 * timer_create is replaced entirely: musl's PS4 build passes a Linux-layout ksigevent with Linux
 * SIGEV_* values to libkernel's FreeBSD ktimer_create. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <time.h>
#include "bsd_abi.h"

/* FreeBSD <sys/time.h> / <sys/signal.h> values */
enum {
	BSD_CLOCK_REALTIME = 0,
	BSD_CLOCK_PROF = 2,             /* user + system CPU time of the process */
	BSD_CLOCK_MONOTONIC = 4,
	BSD_CLOCK_UPTIME = 5,
	BSD_CLOCK_THREAD_CPUTIME_ID = 14,
	BSD_SIGEV_NONE = 0,
	BSD_SIGEV_SIGNAL = 1,
};

static clockid_t bsd_clock(clockid_t c)
{
	switch (c) {
	case CLOCK_REALTIME:
	case CLOCK_REALTIME_COARSE:
	case CLOCK_REALTIME_ALARM:
	case CLOCK_TAI:
		return BSD_CLOCK_REALTIME;
	case CLOCK_MONOTONIC:
	case CLOCK_MONOTONIC_RAW:
	case CLOCK_MONOTONIC_COARSE:
		return BSD_CLOCK_MONOTONIC;
	case CLOCK_BOOTTIME:
	case CLOCK_BOOTTIME_ALARM:
		return BSD_CLOCK_UPTIME;
	case CLOCK_PROCESS_CPUTIME_ID:
		return BSD_CLOCK_PROF;
	case CLOCK_THREAD_CPUTIME_ID:
		return BSD_CLOCK_THREAD_CPUTIME_ID;
	default:
		return c; /* negative IDs (clock_getcpuclockid) and anything unknown: pass through */
	}
}

static clockid_t linux_clock(clockid_t c)
{
	switch (c) {
	case BSD_CLOCK_REALTIME: return CLOCK_REALTIME;
	case BSD_CLOCK_MONOTONIC: return CLOCK_MONOTONIC;
	case BSD_CLOCK_UPTIME: return CLOCK_BOOTTIME;
	case BSD_CLOCK_PROF: return CLOCK_PROCESS_CPUTIME_ID;
	case BSD_CLOCK_THREAD_CPUTIME_ID: return CLOCK_THREAD_CPUTIME_ID;
	default: return c;
	}
}

int __real_clock_gettime(clockid_t, struct timespec *);
int __real_clock_getres(clockid_t, struct timespec *);
int __real_pthread_condattr_setclock(pthread_condattr_t *, clockid_t);
int __real_pthread_condattr_getclock(const pthread_condattr_t *, clockid_t *);

int __wrap_clock_gettime(clockid_t c, struct timespec *ts)
{
	return __real_clock_gettime(bsd_clock(c), ts);
}

int __wrap_clock_getres(clockid_t c, struct timespec *ts)
{
	return __real_clock_getres(bsd_clock(c), ts);
}

int __real_clock_settime(clockid_t, const struct timespec *);

int __wrap_clock_settime(clockid_t c, const struct timespec *ts)
{
	return __real_clock_settime(bsd_clock(c), ts);
}

/* musl's PS4 __clock_nanosleep ignores the clock and TIMER_ABSTIME (always a relative nanosleep), so
 * an absolute CLOCK_MONOTONIC deadline would sleep for the whole uptime. musl's own callers
 * (nanosleep, thrd_sleep) use __clock_nanosleep(CLOCK_REALTIME, 0) directly, which is correct and
 * not affected by --wrap; this fixes everyone else. */
int __wrap_clock_nanosleep(clockid_t c, int flags, const struct timespec *req, struct timespec *rem)
{
	struct timespec rel = *req;

	if (c == CLOCK_PROCESS_CPUTIME_ID || c == CLOCK_THREAD_CPUTIME_ID || c < 0)
		return ENOTSUP;
	if (flags & TIMER_ABSTIME) {
		struct timespec now;
		if (__real_clock_gettime(bsd_clock(c), &now))
			return errno;
		rel.tv_sec = req->tv_sec - now.tv_sec;
		rel.tv_nsec = req->tv_nsec - now.tv_nsec;
		if (rel.tv_nsec < 0) {
			rel.tv_nsec += 1000000000L;
			rel.tv_sec--;
		}
		if (rel.tv_sec < 0)
			return 0;
		rem = 0; /* not reported for absolute sleeps */
	}
	return nanosleep(&rel, rem) ? errno : 0;
}

int __wrap_pthread_condattr_setclock(pthread_condattr_t *a, clockid_t c)
{
	return __real_pthread_condattr_setclock(a, bsd_clock(c));
}

int __wrap_pthread_condattr_getclock(const pthread_condattr_t *a, clockid_t *c)
{
	int r = __real_pthread_condattr_getclock(a, c);
	if (!r && c)
		*c = linux_clock(*c);
	return r;
}

/* FreeBSD struct sigevent (same layout as the toolchain's <signal.h>, but FreeBSD SIGEV_* values) */
struct bsd_sigevent {
	int sigev_notify;
	int sigev_signo;
	union sigval sigev_value;
	long spare[8];
};
_Static_assert(sizeof(struct bsd_sigevent) == sizeof(struct sigevent), "sigevent layout");

int ktimer_create(clockid_t, struct bsd_sigevent *, int *); /* libkernel */

int __wrap_timer_create(clockid_t c, struct sigevent *restrict evp, timer_t *restrict res)
{
	struct bsd_sigevent kev = {0}, *kevp = 0;
	int id;

	if (evp) {
		switch (evp->sigev_notify) {
		case SIGEV_NONE: kev.sigev_notify = BSD_SIGEV_NONE; break;
		case SIGEV_SIGNAL: kev.sigev_notify = BSD_SIGEV_SIGNAL; break;
		default: errno = ENOTSUP; return -1; /* SIGEV_THREAD: not supported by musl's PS4 build either */
		}
		kev.sigev_signo = evp->sigev_notify == SIGEV_SIGNAL ? bsd_signo(evp->sigev_signo) : 0;
		if (kev.sigev_signo < 0) { errno = EINVAL; return -1; }
		kev.sigev_value = evp->sigev_value;
		kevp = &kev;
	}
	if (ktimer_create(bsd_clock(c), kevp, &id) < 0)
		return -1;
	*res = (timer_t)(intptr_t)id;
	return 0;
}
