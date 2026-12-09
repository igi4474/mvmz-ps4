/* PS4: sysconf / getrlimit / setrlimit / fcntl translation, musl (Linux constants) -> libkernel
 * (FreeBSD). See compat/bsd_abi.h and docs/NOTES.md.
 *
 * sysconf: the toolchain's <unistd.h> has Linux _SC_* numbers. _SC_PAGESIZE is 30, which FreeBSD's
 * sysconf reads as _SC_MEMLOCK, so Ruby's fiber pool got a garbage page size and ruby_setup failed in
 * Init_Cont (rubytest run 4: "TypeError: wrong argument type false (expected Class)" -- the
 * FiberError raised there didn't exist yet). Names without a FreeBSD equivalent fail with EINVAL. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <sys/resource.h>
#include <unistd.h>

long __real_sysconf(int);

/* FreeBSD <unistd.h> numbers */
static int bsd_sc(int name)
{
	switch (name) {
	case _SC_ARG_MAX: return 1;
	case _SC_CHILD_MAX: return 2;
	case _SC_CLK_TCK: return 3;
	case _SC_NGROUPS_MAX: return 4;
	case _SC_OPEN_MAX: return 5;
	case _SC_JOB_CONTROL: return 6;
	case _SC_SAVED_IDS: return 7;
	case _SC_VERSION: return 8;
	case _SC_BC_BASE_MAX: return 9;
	case _SC_BC_DIM_MAX: return 10;
	case _SC_BC_SCALE_MAX: return 11;
	case _SC_BC_STRING_MAX: return 12;
	case _SC_COLL_WEIGHTS_MAX: return 13;
	case _SC_EXPR_NEST_MAX: return 14;
	case _SC_LINE_MAX: return 15;
	case _SC_RE_DUP_MAX: return 16;
	case _SC_STREAM_MAX: return 26;
	case _SC_TZNAME_MAX: return 27;
	case _SC_ASYNCHRONOUS_IO: return 28;
	case _SC_MAPPED_FILES: return 29;
	case _SC_MEMLOCK: return 30;
	case _SC_MEMLOCK_RANGE: return 31;
	case _SC_MEMORY_PROTECTION: return 32;
	case _SC_MESSAGE_PASSING: return 33;
	case _SC_PRIORITIZED_IO: return 34;
	case _SC_PRIORITY_SCHEDULING: return 35;
	case _SC_REALTIME_SIGNALS: return 36;
	case _SC_SEMAPHORES: return 37;
	case _SC_FSYNC: return 38;
	case _SC_SHARED_MEMORY_OBJECTS: return 39;
	case _SC_SYNCHRONIZED_IO: return 40;
	case _SC_TIMERS: return 41;
	case _SC_AIO_LISTIO_MAX: return 42;
	case _SC_AIO_MAX: return 43;
	case _SC_AIO_PRIO_DELTA_MAX: return 44;
	case _SC_DELAYTIMER_MAX: return 45;
	case _SC_MQ_OPEN_MAX: return 46;
	case _SC_RTSIG_MAX: return 48;
	case _SC_SEM_NSEMS_MAX: return 49;
	case _SC_SEM_VALUE_MAX: return 50;
	case _SC_SIGQUEUE_MAX: return 51;
	case _SC_TIMER_MAX: return 52;
	case _SC_IOV_MAX: return 56;
	case _SC_NPROCESSORS_CONF: return 57;
	case _SC_NPROCESSORS_ONLN: return 58;
	case _SC_GETGR_R_SIZE_MAX: return 70;
	case _SC_GETPW_R_SIZE_MAX: return 71;
	case _SC_HOST_NAME_MAX: return 72;
	case _SC_LOGIN_NAME_MAX: return 73;
	case _SC_MONOTONIC_CLOCK: return 74;
	case _SC_THREAD_ATTR_STACKADDR: return 82;
	case _SC_THREAD_ATTR_STACKSIZE: return 83;
	case _SC_THREAD_CPUTIME: return 84;
	case _SC_THREAD_DESTRUCTOR_ITERATIONS: return 85;
	case _SC_THREAD_KEYS_MAX: return 86;
	case _SC_THREAD_PRIO_INHERIT: return 87;
	case _SC_THREAD_PRIO_PROTECT: return 88;
	case _SC_THREAD_PRIORITY_SCHEDULING: return 89;
	case _SC_THREAD_PROCESS_SHARED: return 90;
	case _SC_THREAD_SAFE_FUNCTIONS: return 91;
	case _SC_THREAD_STACK_MIN: return 93;
	case _SC_THREAD_THREADS_MAX: return 94;
	case _SC_THREADS: return 96;
	case _SC_PHYS_PAGES: return 121;
	default: return -1;
	}
}

long __wrap_sysconf(int name)
{
	if (name == _SC_PAGESIZE) /* libkernel's getpagesize: the kernel's real page size */
		return getpagesize();
	int b = bsd_sc(name);
	if (b < 0) {
		errno = EINVAL;
		return -1;
	}
	return __real_sysconf(b);
}

/* ------------------------------------------------------------------ rlimits */
/* FreeBSD <sys/resource.h> */
#define BSD_RLIM_INFINITY ((rlim_t)(((uint64_t)1 << 63) - 1))

static int bsd_rlimit(int r)
{
	switch (r) {
	case RLIMIT_CPU: return 0;
	case RLIMIT_FSIZE: return 1;
	case RLIMIT_DATA: return 2;
	case RLIMIT_STACK: return 3;
	case RLIMIT_CORE: return 4;
	case RLIMIT_RSS: return 5;
	case RLIMIT_MEMLOCK: return 6;
	case RLIMIT_NPROC: return 7;
	case RLIMIT_NOFILE: return 8;
	case RLIMIT_AS: return 10;
	default: return -1; /* LOCKS, SIGPENDING, MSGQUEUE, NICE, RTPRIO, RTTIME: Linux-only */
	}
}

static rlim_t lx_rlim(rlim_t v) { return v == BSD_RLIM_INFINITY ? RLIM_INFINITY : v; }
static rlim_t bsd_rlim(rlim_t v) { return v == RLIM_INFINITY ? BSD_RLIM_INFINITY : v; }

int __real_getrlimit(int, struct rlimit *);
int __real_setrlimit(int, const struct rlimit *);

int __wrap_getrlimit(int res, struct rlimit *rl)
{
	int b = bsd_rlimit(res);
	if (b < 0) { errno = EINVAL; return -1; }
	if (__real_getrlimit(b, rl) != 0)
		return -1;
	rl->rlim_cur = lx_rlim(rl->rlim_cur);
	rl->rlim_max = lx_rlim(rl->rlim_max);
	return 0;
}

int __wrap_setrlimit(int res, const struct rlimit *rl)
{
	int b = bsd_rlimit(res);
	if (b < 0) { errno = EINVAL; return -1; }
	struct rlimit k = {bsd_rlim(rl->rlim_cur), bsd_rlim(rl->rlim_max)};
	return __real_setrlimit(b, &k);
}

/* ------------------------------------------------------------------ fcntl */
/* F_DUPFD..F_SETFL and F_GETLK/F_SETLK/F_SETLKW (11-13) already have the FreeBSD numbers.
 * F_DUPFD_CLOEXEC (Linux 1030, FreeBSD 10+: 17) doesn't exist in the PS4 kernel at all (run 5: 17 ->
 * EOPNOTSUPP), so it is emulated with F_DUPFD + F_SETFD (not atomic, but nothing forks on PS4).
 * Not translated (unused): F_GETOWN/F_SETOWN, and record locks' struct flock / F_RDLCK.. values
 * (Ruby's File#flock uses flock(2)). */
int __real_fcntl(int, int, ...);

int __wrap_fcntl(int fd, int cmd, ...)
{
	va_list ap;
	va_start(ap, cmd);
	long arg = va_arg(ap, long); /* int or pointer; every fcntl command takes at most one */
	va_end(ap);
	if (cmd == F_DUPFD_CLOEXEC) {
		int nfd = __real_fcntl(fd, F_DUPFD, arg);
		if (nfd >= 0 && __real_fcntl(nfd, F_SETFD, FD_CLOEXEC) < 0) {
			int e = errno;
			close(nfd);
			errno = e;
			return -1;
		}
		return nfd;
	}
	return __real_fcntl(fd, cmd, arg);
}
