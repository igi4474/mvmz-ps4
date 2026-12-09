/* PS4: musl's headers (as built for PS4) keep Linux values for several constant families whose
 * functions bind to Sony's libkernel, which is FreeBSD. Struct layouts mostly were adapted
 * (sigset_t, struct sigaction, siginfo_t, struct stat), the constants were not. Measured/checked
 * against the toolchain headers in docs/NOTES.md ("musl constants vs libkernel").
 *
 * Shared translation helpers for compat/abi_*.c and compat/clock_ids.c. musl value in, FreeBSD
 * value out (bsd_*), and back (linux_*). */
#ifndef PS4COMPAT_BSD_ABI_H
#define PS4COMPAT_BSD_ABI_H

#include <signal.h>

/* FreeBSD <sys/signal.h> */
enum {
	BSD_SIGHUP = 1, BSD_SIGINT = 2, BSD_SIGQUIT = 3, BSD_SIGILL = 4, BSD_SIGTRAP = 5,
	BSD_SIGABRT = 6, BSD_SIGEMT = 7, BSD_SIGFPE = 8, BSD_SIGKILL = 9, BSD_SIGBUS = 10,
	BSD_SIGSEGV = 11, BSD_SIGSYS = 12, BSD_SIGPIPE = 13, BSD_SIGALRM = 14, BSD_SIGTERM = 15,
	BSD_SIGURG = 16, BSD_SIGSTOP = 17, BSD_SIGTSTP = 18, BSD_SIGCONT = 19, BSD_SIGCHLD = 20,
	BSD_SIGTTIN = 21, BSD_SIGTTOU = 22, BSD_SIGIO = 23, BSD_SIGXCPU = 24, BSD_SIGXFSZ = 25,
	BSD_SIGVTALRM = 26, BSD_SIGPROF = 27, BSD_SIGWINCH = 28, BSD_SIGINFO = 29, BSD_SIGUSR1 = 30,
	BSD_SIGUSR2 = 31, BSD_SIGRTMIN = 65, BSD_SIGRTMAX = 126,
	BSD_NSIG = 128,
};

/* musl (Linux numbering) -> FreeBSD. 0 stays 0 (kill(pid, 0) probes); -1 means "no such signal". */
static inline int bsd_signo(int s)
{
	switch (s) {
	case 0: return 0;
	case SIGHUP: return BSD_SIGHUP;
	case SIGINT: return BSD_SIGINT;
	case SIGQUIT: return BSD_SIGQUIT;
	case SIGILL: return BSD_SIGILL;
	case SIGTRAP: return BSD_SIGTRAP;
	case SIGABRT: return BSD_SIGABRT;
	case SIGBUS: return BSD_SIGBUS;
	case SIGFPE: return BSD_SIGFPE;
	case SIGKILL: return BSD_SIGKILL;
	case SIGUSR1: return BSD_SIGUSR1;
	case SIGSEGV: return BSD_SIGSEGV;
	case SIGUSR2: return BSD_SIGUSR2;
	case SIGPIPE: return BSD_SIGPIPE;
	case SIGALRM: return BSD_SIGALRM;
	case SIGTERM: return BSD_SIGTERM;
	case SIGCHLD: return BSD_SIGCHLD;
	case SIGCONT: return BSD_SIGCONT;
	case SIGSTOP: return BSD_SIGSTOP;
	case SIGTSTP: return BSD_SIGTSTP;
	case SIGTTIN: return BSD_SIGTTIN;
	case SIGTTOU: return BSD_SIGTTOU;
	case SIGURG: return BSD_SIGURG;
	case SIGXCPU: return BSD_SIGXCPU;
	case SIGXFSZ: return BSD_SIGXFSZ;
	case SIGVTALRM: return BSD_SIGVTALRM;
	case SIGPROF: return BSD_SIGPROF;
	case SIGWINCH: return BSD_SIGWINCH;
	case SIGIO: return BSD_SIGIO;
	case SIGSYS: return BSD_SIGSYS;
	default:
		/* Linux real-time signals 32..64 -> FreeBSD 65..97; SIGSTKFLT (16), SIGPWR (30): none */
		if (s >= 32 && s <= 64)
			return BSD_SIGRTMIN + (s - 32);
		return -1;
	}
}

/* FreeBSD -> musl numbering, for what the kernel hands back (handler argument, si_signo).
 * FreeBSD-only signals (SIGEMT, SIGINFO, internal 32/33) have no Linux number: passed through. */
static inline int linux_signo(int b)
{
	switch (b) {
	case BSD_SIGBUS: return SIGBUS;
	case BSD_SIGSYS: return SIGSYS;
	case BSD_SIGURG: return SIGURG;
	case BSD_SIGSTOP: return SIGSTOP;
	case BSD_SIGTSTP: return SIGTSTP;
	case BSD_SIGCONT: return SIGCONT;
	case BSD_SIGCHLD: return SIGCHLD;
	case BSD_SIGIO: return SIGIO;
	case BSD_SIGUSR1: return SIGUSR1;
	case BSD_SIGUSR2: return SIGUSR2;
	default:
		if (b >= BSD_SIGRTMIN && b <= BSD_SIGRTMIN + 32)
			return 32 + (b - BSD_SIGRTMIN);
		return b; /* 1-6, 8, 9, 11, 13-15, 21, 22, 24-28 are the same in both */
	}
}

#endif
