// Working directory and path resolution for PS4 (ld --wrap, see docs/NOTES.md phase 5).
//
// The PacBrew musl can't do these on PS4:
//  - getcwd(): always ENOSYS (the FreeBSD __getcwd syscall is only exported by libkernel_sys, and
//    musl's PS4 build makes no direct syscalls).
//  - realpath(): musl's opens the path with O_PATH and readlink()s /proc/self/fd/N (no /proc here).
//  - fstatat(): always ENOSYS.
// mkxp-z (ghc::filesystem current_path/absolute) and Ruby (Dir.pwd, File.expand_path,
// File.realpath, require) need them. So: chdir() is wrapped to remember the absolute, normalized
// path it switched to, getcwd() answers from that, realpath() resolves lexically against it and
// checks that the result exists (symlinks are not followed: none on the PS4's /data or /app0), and
// fstatat() handles AT_FDCWD / absolute paths with stat()/lstat().
// The process starts with an unknown cwd, assumed "/": call chdir() with an absolute path first
// (mkxp-z's main() does).
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_cwd[PATH_MAX] = "/";
static volatile int g_lock;

static void lock(void) { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) {} }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

// out = normalized absolute path of p (relative to the tracked cwd); "." and ".." and repeated
// slashes are resolved lexically. Returns 0, or -1 with errno set.
static int make_abs(const char *p, char out[PATH_MAX]) {
	char tmp[PATH_MAX * 2];
	if (!p) { errno = EINVAL; return -1; }
	if (!*p) { errno = ENOENT; return -1; }
	if (p[0] == '/') {
		if (strlen(p) >= sizeof(tmp)) { errno = ENAMETOOLONG; return -1; }
		strcpy(tmp, p);
	} else {
		lock();
		size_t n = strlen(g_cwd);
		int fits = n + 1 + strlen(p) < sizeof(tmp);
		if (fits) {
			memcpy(tmp, g_cwd, n);
			tmp[n] = '/';
			strcpy(tmp + n + 1, p);
		}
		unlock();
		if (!fits) { errno = ENAMETOOLONG; return -1; }
	}
	size_t len = 0;   // output length; out never ends with '/' except for the root
	out[0] = '/';
	out[1] = 0;
	char *s = tmp;
	while (*s) {
		while (*s == '/') s++;
		if (!*s) break;
		char *e = s;
		while (*e && *e != '/') e++;
		size_t cl = e - s;
		if (cl == 1 && s[0] == '.') {
			// skip
		} else if (cl == 2 && s[0] == '.' && s[1] == '.') {
			while (len > 0 && out[len] != '/') len--;   // drop the last component
			if (len == 0) { out[1] = 0; } else { out[len] = 0; }
		} else {
			if (len + 1 + cl >= PATH_MAX) { errno = ENAMETOOLONG; return -1; }
			out[len] = '/';
			memcpy(out + len + 1, s, cl);
			len += 1 + cl;
			out[len] = 0;
		}
		s = e;
	}
	if (len == 0) { out[0] = '/'; out[1] = 0; }
	return 0;
}

int __real_chdir(const char *path);
int __wrap_chdir(const char *path) {
	char abs[PATH_MAX];
	if (make_abs(path, abs) != 0) return -1;
	int r = __real_chdir(abs);
	if (r == 0) {
		lock();
		strcpy(g_cwd, abs);
		unlock();
	}
	return r;
}

char *__wrap_getcwd(char *buf, size_t size) {
	char cur[PATH_MAX];
	lock();
	strcpy(cur, g_cwd);
	unlock();
	size_t need = strlen(cur) + 1;
	if (!buf) {   // glibc/musl extension: allocate (at least size bytes when size > 0)
		if (size && size < need) { errno = ERANGE; return NULL; }
		buf = malloc(size > need ? size : need);
		if (!buf) { errno = ENOMEM; return NULL; }
	} else if (size == 0) {
		errno = EINVAL;
		return NULL;
	} else if (size < need) {
		errno = ERANGE;
		return NULL;
	}
	memcpy(buf, cur, need);
	return buf;
}

char *__wrap_realpath(const char *restrict path, char *restrict resolved) {
	char abs[PATH_MAX];
	struct stat st;
	if (make_abs(path, abs) != 0) return NULL;
	if (stat(abs, &st) != 0) return NULL;   // errno from stat (ENOENT, ENOTDIR, ...)
	if (resolved) {
		strcpy(resolved, abs);
		return resolved;
	}
	char *r = strdup(abs);
	if (!r) errno = ENOMEM;
	return r;
}

int __wrap_fstatat(int fd, const char *restrict path, struct stat *restrict st, int flag) {
	if (!path) { errno = EFAULT; return -1; }
	if (fd == AT_FDCWD || path[0] == '/') {
		if (flag & ~AT_SYMLINK_NOFOLLOW) { errno = EINVAL; return -1; }
		return (flag & AT_SYMLINK_NOFOLLOW) ? lstat(path, st) : stat(path, st);
	}
	errno = ENOSYS;   // relative to a directory fd: no way to get the fd's path on PS4
	return -1;
}

// Relative paths -> absolute (against the tracked cwd) for every path-taking libkernel import the
// mkxp-z ELF has, so nothing depends on how the PS4 kernel resolves relative paths (run 1:
// lstat("mkxp.json") right after chdir("/app0/") failed with an error other than ENOENT).
#include <stdarg.h>
#include <sys/time.h>

#define ABS_OR_FAIL(p, buf) \
	char buf[PATH_MAX]; \
	if ((p) && (p)[0] != '/' && (p)[0]) { if (make_abs((p), buf) != 0) return -1; (p) = buf; }

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...) {
	mode_t mode = 0;
	if (flags & O_CREAT) {
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	ABS_OR_FAIL(path, abs);
	return __real_open(path, flags, mode);
}

int __real_stat(const char *, struct stat *);
int __real_lstat(const char *, struct stat *);
int __real_access(const char *, int);
int __real_mkdir(const char *, mode_t);
int __real_rmdir(const char *);
int __real_unlink(const char *);
int __real_rename(const char *, const char *);
int __real_chmod(const char *, mode_t);
int __real_truncate(const char *, off_t);
int __real_utimes(const char *, const struct timeval *);

int __wrap_stat(const char *p, struct stat *st) { ABS_OR_FAIL(p, a); return __real_stat(p, st); }
int __wrap_lstat(const char *p, struct stat *st) { ABS_OR_FAIL(p, a); return __real_lstat(p, st); }
int __wrap_access(const char *p, int m) { ABS_OR_FAIL(p, a); return __real_access(p, m); }
int __wrap_mkdir(const char *p, mode_t m) { ABS_OR_FAIL(p, a); return __real_mkdir(p, m); }
int __wrap_rmdir(const char *p) { ABS_OR_FAIL(p, a); return __real_rmdir(p); }
int __wrap_unlink(const char *p) { ABS_OR_FAIL(p, a); return __real_unlink(p); }
int __wrap_chmod(const char *p, mode_t m) { ABS_OR_FAIL(p, a); return __real_chmod(p, m); }
int __wrap_truncate(const char *p, off_t l) { ABS_OR_FAIL(p, a); return __real_truncate(p, l); }
int __wrap_utimes(const char *p, const struct timeval *t) { ABS_OR_FAIL(p, a); return __real_utimes(p, t); }
int __wrap_rename(const char *o, const char *n) {
	ABS_OR_FAIL(o, a1);
	ABS_OR_FAIL(n, a2);
	return __real_rename(o, n);
}
