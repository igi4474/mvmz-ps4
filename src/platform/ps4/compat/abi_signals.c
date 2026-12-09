/* PS4: signal API translation, musl (Linux constants) -> libkernel (FreeBSD).
 *
 * The toolchain's <signal.h> has FreeBSD struct layouts for sigset_t / struct sigaction / siginfo_t,
 * but Linux values for the signal numbers, SA_* flags, SIG_BLOCK/UNBLOCK/SETMASK, SS_* flags, and
 * the Linux field order of stack_t. All of these functions resolve to libkernel. Effects before this
 * file existed:
 *  - SA_SIGINFO (Linux 4) is FreeBSD SA_RESETHAND: every SA_SIGINFO handler (all of Ruby's) was
 *    reset to SIG_DFL after its first signal, so e.g. Ruby's second SIGVTALRM would kill the process.
 *  - SIG_BLOCK (Linux 0) is invalid on FreeBSD (1..3): pthread_sigmask(SIG_BLOCK) failed with
 *    EINVAL and SIG_SETMASK (2) acted as SIG_UNBLOCK. Seen on hardware: rubytest's watchdog thread
 *    could not block SIGVTALRM (run 4).
 *  - SIGUSR1/2, SIGBUS, SIGCHLD, ... have different numbers.
 * Fixed at the final link with ld --wrap (list in scripts/build-compat.sh). Handlers run through a
 * trampoline so they see musl numbers again (argument and si_signo).
 *
 * Not translated (unused by mkxp-z and its deps, see docs/NOTES.md): sigwait/sigwaitinfo/
 * sigtimedwait return values, sigqueue, ucontext (disabled in the Ruby build). */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <sys/types.h>
#include "bsd_abi.h"

/* FreeBSD <sys/signal.h> */
enum {
	BSD_SA_ONSTACK = 0x0001,
	BSD_SA_RESTART = 0x0002,
	BSD_SA_RESETHAND = 0x0004,
	BSD_SA_NOCLDSTOP = 0x0008,
	BSD_SA_NODEFER = 0x0010,
	BSD_SA_NOCLDWAIT = 0x0020,
	BSD_SA_SIGINFO = 0x0040,
	BSD_SIG_BLOCK = 1,
	BSD_SIG_UNBLOCK = 2,
	BSD_SIG_SETMASK = 3,
	BSD_SS_ONSTACK = 0x0001,
	BSD_SS_DISABLE = 0x0004,
};

static const struct { int lx, bsd; } sa_map[] = {
	{SA_ONSTACK, BSD_SA_ONSTACK},     {SA_RESTART, BSD_SA_RESTART},
	{SA_RESETHAND, BSD_SA_RESETHAND}, {SA_NOCLDSTOP, BSD_SA_NOCLDSTOP},
	{SA_NODEFER, BSD_SA_NODEFER},     {SA_NOCLDWAIT, BSD_SA_NOCLDWAIT},
	{SA_SIGINFO, BSD_SA_SIGINFO},
	/* SA_RESTORER: Linux-only, dropped */
};

static int bsd_sa_flags(int f)
{
	int r = 0;
	for (size_t i = 0; i < sizeof(sa_map) / sizeof(sa_map[0]); i++)
		if (f & sa_map[i].lx)
			r |= sa_map[i].bsd;
	return r;
}

static int linux_sa_flags(int f)
{
	int r = 0;
	for (size_t i = 0; i < sizeof(sa_map) / sizeof(sa_map[0]); i++)
		if (f & sa_map[i].bsd)
			r |= sa_map[i].lx;
	return r;
}

static int bsd_how(int how)
{
	switch (how) {
	case SIG_BLOCK: return BSD_SIG_BLOCK;
	case SIG_UNBLOCK: return BSD_SIG_UNBLOCK;
	case SIG_SETMASK: return BSD_SIG_SETMASK;
	default: return -1;
	}
}

/* ------------------------------------------------------------------ sigaction + trampolines */
typedef void (*plain_fn)(int);
typedef void (*info_fn)(int, siginfo_t *, void *);

/* the program's handler per FreeBSD signal number, and the musl sa_flags it was installed with */
static void *volatile user_handler[BSD_NSIG];
static volatile int user_flags[BSD_NSIG];

static void tramp_info(int bsig, siginfo_t *si, void *ctx)
{
	int sig = linux_signo(bsig);
	if (si)
		si->si_signo = sig;
	((info_fn)user_handler[bsig])(sig, si, ctx);
}

static void tramp_plain(int bsig)
{
	((plain_fn)user_handler[bsig])(linux_signo(bsig));
}

int __real_sigaction(int, const struct sigaction *, struct sigaction *);

static int do_sigaction(int sig, const struct sigaction *act, struct sigaction *old)
{
	int bsig = bsd_signo(sig);
	if (bsig <= 0 || bsig >= BSD_NSIG) {
		errno = EINVAL;
		return -1;
	}
	void *prev_handler = user_handler[bsig];
	int prev_flags = user_flags[bsig];
	struct sigaction k, ko;

	if (act) {
		k = *act; /* sa_mask: FreeBSD layout already, its bits set through our sigaddset */
		k.sa_flags = bsd_sa_flags(act->sa_flags);
		if (act->sa_handler != SIG_DFL && act->sa_handler != SIG_IGN && act->sa_handler != SIG_ERR) {
			user_handler[bsig] = (act->sa_flags & SA_SIGINFO) ? (void *)act->sa_sigaction : (void *)act->sa_handler;
			user_flags[bsig] = act->sa_flags;
			if (act->sa_flags & SA_SIGINFO)
				k.sa_sigaction = tramp_info;
			else
				k.sa_handler = tramp_plain;
		}
	}
	if (__real_sigaction(bsig, act ? &k : NULL, old ? &ko : NULL) != 0) {
		user_handler[bsig] = prev_handler;
		user_flags[bsig] = prev_flags;
		return -1;
	}
	if (old) {
		*old = ko;
		old->sa_flags = linux_sa_flags(ko.sa_flags);
		if ((ko.sa_flags & BSD_SA_SIGINFO) ? ko.sa_sigaction == tramp_info : ko.sa_handler == tramp_plain) {
			if (prev_flags & SA_SIGINFO)
				old->sa_sigaction = (info_fn)prev_handler;
			else
				old->sa_handler = (plain_fn)prev_handler;
			old->sa_flags = prev_flags;
		}
	}
	return 0;
}

int __wrap_sigaction(int sig, const struct sigaction *act, struct sigaction *old)
{
	return do_sigaction(sig, act, old);
}

/* musl semantics: BSD-style signal(), handler stays installed, syscalls restart */
void (*__wrap_signal(int sig, void (*fn)(int)))(int)
{
	struct sigaction sa = {0}, old;
	sa.sa_handler = fn;
	sa.sa_flags = SA_RESTART;
	if (do_sigaction(sig, &sa, &old) != 0)
		return SIG_ERR;
	return old.sa_handler;
}

/* ------------------------------------------------------------------ sending signals */
int __real_kill(pid_t, int);
int __real_raise(int);
int __real_pthread_kill(pthread_t, int);

int __wrap_kill(pid_t pid, int sig)
{
	int b = bsd_signo(sig);
	if (b < 0) { errno = EINVAL; return -1; }
	return __real_kill(pid, b);
}

int __wrap_raise(int sig)
{
	int b = bsd_signo(sig);
	if (b <= 0) { errno = EINVAL; return -1; }
	return __real_raise(b);
}

int __wrap_pthread_kill(pthread_t t, int sig)
{
	int b = bsd_signo(sig);
	if (b < 0)
		return EINVAL;
	return __real_pthread_kill(t, b);
}

/* ------------------------------------------------------------------ signal sets and masks */
int __real_sigaddset(sigset_t *, int);
int __real_sigdelset(sigset_t *, int);
int __real_sigismember(const sigset_t *, int);
int __real_sigprocmask(int, const sigset_t *, sigset_t *);
int __real_pthread_sigmask(int, const sigset_t *, sigset_t *);

int __wrap_sigaddset(sigset_t *set, int sig)
{
	int b = bsd_signo(sig);
	if (b <= 0) { errno = EINVAL; return -1; }
	return __real_sigaddset(set, b);
}

int __wrap_sigdelset(sigset_t *set, int sig)
{
	int b = bsd_signo(sig);
	if (b <= 0) { errno = EINVAL; return -1; }
	return __real_sigdelset(set, b);
}

int __wrap_sigismember(const sigset_t *set, int sig)
{
	int b = bsd_signo(sig);
	if (b <= 0) { errno = EINVAL; return -1; }
	return __real_sigismember(set, b);
}

int __wrap_sigprocmask(int how, const sigset_t *set, sigset_t *old)
{
	int h = bsd_how(how);
	if (h < 0) {
		if (set) { errno = EINVAL; return -1; }
		h = BSD_SIG_BLOCK; /* how is ignored when only querying */
	}
	return __real_sigprocmask(h, set, old);
}

int __wrap_pthread_sigmask(int how, const sigset_t *set, sigset_t *old)
{
	int h = bsd_how(how);
	if (h < 0) {
		if (set)
			return EINVAL;
		h = BSD_SIG_BLOCK;
	}
	return __real_pthread_sigmask(h, set, old);
}

/* ------------------------------------------------------------------ sigaltstack */
struct bsd_stack {
	void *ss_sp;
	size_t ss_size;
	int ss_flags;
};
_Static_assert(sizeof(struct bsd_stack) == sizeof(stack_t), "stack_t size");

int __real_sigaltstack(const struct bsd_stack *, struct bsd_stack *);

int __wrap_sigaltstack(const stack_t *ss, stack_t *old)
{
	struct bsd_stack k, ko;
	if (ss) {
		if (ss->ss_flags & ~(SS_DISABLE | SS_ONSTACK)) { errno = EINVAL; return -1; }
		k.ss_sp = ss->ss_sp;
		k.ss_size = ss->ss_size;
		k.ss_flags = (ss->ss_flags & SS_DISABLE) ? BSD_SS_DISABLE : 0;
	}
	if (__real_sigaltstack(ss ? &k : NULL, old ? &ko : NULL) != 0)
		return -1;
	if (old) {
		old->ss_sp = ko.ss_sp;
		old->ss_size = ko.ss_size;
		old->ss_flags = ((ko.ss_flags & BSD_SS_DISABLE) ? SS_DISABLE : 0) |
		                ((ko.ss_flags & BSD_SS_ONSTACK) ? SS_ONSTACK : 0);
	}
	return 0;
}
