#include "nwjs/fs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host/fileio.h"
#include "host/log.h"
#include "net/files.h"

#define PATH_MAX_ 1024

static const char *code_of(int e)
{
    switch (e) {
    case ENOENT: return "ENOENT";
    case EACCES: return "EACCES";
    case EPERM: return "EPERM";
    case EEXIST: return "EEXIST";
    case ENOTDIR: return "ENOTDIR";
    case EISDIR: return "EISDIR";
    case ENOTEMPTY: return "ENOTEMPTY";
    case ENOSPC: return "ENOSPC";
    case ENAMETOOLONG: return "ENAMETOOLONG";
    case EINVAL: return "EINVAL";
    default: return "EIO";
    }
}

static const char *text_of(int e)
{
    switch (e) {
    case ENOENT: return "no such file or directory";
    case EACCES: return "permission denied";
    case EPERM: return "operation not permitted";
    case EEXIST: return "file already exists";
    case ENOTDIR: return "not a directory";
    case EISDIR: return "illegal operation on a directory";
    case ENOTEMPTY: return "directory not empty";
    case ENOSPC: return "no space left on device";
    case ENAMETOOLONG: return "name too long";
    case EINVAL: return "invalid argument";
    default: return "i/o error";
    }
}

// Throws a Node-style error, e.g. "ENOENT: no such file or directory, open '/x'"
static mjs_val throw_fs(mjs_ctx *ctx, int e, const char *syscall, const char *path)
{
    char msg[PATH_MAX_ + 128];
    snprintf(msg, sizeof msg, "%s: %s, %s '%s'", code_of(e), text_of(e), syscall, path);
    mjs_val err = mjs_new_error(ctx);
    mjs_set_property_str(ctx, err, "message", mjs_new_string(ctx, msg));
    mjs_set_property_str(ctx, err, "code", mjs_new_string(ctx, code_of(e)));
    mjs_set_property_str(ctx, err, "errno", mjs_new_int32(ctx, -e));
    mjs_set_property_str(ctx, err, "syscall", mjs_new_string(ctx, syscall));
    mjs_set_property_str(ctx, err, "path", mjs_new_string(ctx, path));
    return mjs_throw(ctx, err);
}

// Resolves argv[i] into out. Returns the kind (0 missing, 1 file, 2 folder), or -1 with an
// exception set (refused path).
static int path_arg(mjs_ctx *ctx, mjs_val v, const char *syscall, char *out, char *given, size_t sz)
{
    size_t n = 0;
    const char *s = mjs_to_cstring_len(ctx, &n, v);
    if (!s)
        return -2;
    // never a shorter path than the one given: cut at a NUL or at the buffer's end, it would name
    // another file
    int bad = strlen(s) != n ? EINVAL : n >= sz ? ENAMETOOLONG : 0;
    snprintf(given, sz, "%s", s);
    mjs_free_cstring(ctx, s);
    if (bad) {
        throw_fs(ctx, bad, syscall, given);
        return -1;
    }
    int k = mvmz_files_resolve_abs(given, out, sz);
    if (k < 0) {
        mvmz_log("fs: %s refused outside the game folder: %s", syscall, given);
        throw_fs(ctx, EACCES, syscall, given);
    }
    return k;
}

static void invalidate_parent(const char *p)
{
    char d[PATH_MAX_];
    snprintf(d, sizeof d, "%s", p);
    char *slash = strrchr(d, '/');
    if (slash && slash != d) {
        *slash = 0;
        mvmz_files_invalidate(d);
    }
}

MJS_FN(f_stat)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "stat", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    struct stat st;
    if (k == 0 || stat(p, &st) != 0)
        return throw_fs(ctx, ENOENT, "stat", g);
    mjs_val o = mjs_new_object(ctx);
    mjs_set_property_str(ctx, o, "kind", mjs_new_int32(ctx, S_ISDIR(st.st_mode) ? 2 : 1));
    mjs_set_property_str(ctx, o, "size", mjs_new_float64(ctx, (double)st.st_size));
    mjs_set_property_str(ctx, o, "mtimeMs", mjs_new_float64(ctx, (double)st.st_mtime * 1000.0));
    return o;
}

MJS_FN(f_read)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "open", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    if (k == 0)
        return throw_fs(ctx, ENOENT, "open", g);
    if (k == 2)
        return throw_fs(ctx, EISDIR, "read", g);
    size_t len;
    errno = 0;
    uint8_t *data = mvmz_read_file(p, &len);
    if (!data)
        return throw_fs(ctx, errno ? errno : EIO, "open", g);
    int text = argc > 1 && mjs_to_bool(ctx, argv[1]);
    mjs_val v = text ? mjs_new_string_len(ctx, (const char *)data, len) : mjs_new_array_buffer_copy(ctx, data, len);
    free(data);
    return v;
}

static int write_all(int fd, const uint8_t *p, size_t n)
{
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

MJS_FN(f_write)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "open", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    if (k == 2)
        return throw_fs(ctx, EISDIR, "open", g);
    int append = argc > 2 && mjs_to_bool(ctx, argv[2]);
    size_t len = 0;
    const uint8_t *data = NULL;
    const char *str = NULL;
    if (argc > 1 && mjs_is_string(argv[1])) {
        str = mjs_to_cstring_len(ctx, &len, argv[1]);
        if (!str)
            return MJS_EXCEPTION;
        data = (const uint8_t *)str;
    } else {
        data = argc > 1 ? mjs_get_array_buffer(ctx, &len, argv[1]) : NULL;
        if (!data)
            return mjs_throw_type_error(ctx, "fsWrite: data must be a string or an ArrayBuffer");
    }
    int rc = 0, e = 0;
    if (append) {
        int fd = open(p, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd < 0 || write_all(fd, data, len) != 0)
            rc = -1, e = errno;
        if (fd >= 0)
            close(fd);
    } else {
        char tmp[PATH_MAX_ + 16];
        snprintf(tmp, sizeof tmp, "%s.mvmz-tmp", p);
        int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0 || write_all(fd, data, len) != 0 || fsync(fd) != 0)
            rc = -1, e = errno;
        if (fd >= 0 && close(fd) != 0 && !rc)
            rc = -1, e = errno;
        if (!rc && rename(tmp, p) != 0)
            rc = -1, e = errno;
        if (rc)
            unlink(tmp);
    }
    if (str)
        mjs_free_cstring(ctx, str);
    if (rc)
        return throw_fs(ctx, e ? e : EIO, "open", g);
    if (k == 0)
        invalidate_parent(p);
    return MJS_UNDEFINED;
}

MJS_FN(f_mkdir)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "mkdir", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    int recursive = argc > 1 && mjs_to_bool(ctx, argv[1]);
    if (k) {
        if (recursive && k == 2)
            return MJS_UNDEFINED;
        return throw_fs(ctx, EEXIST, "mkdir", g);
    }
    if (recursive) {
        for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) {
            *s = 0;
            if (mkdir(p, 0755) != 0 && errno != EEXIST)
                return throw_fs(ctx, errno, "mkdir", g);
            *s = '/';
        }
    }
    if (mkdir(p, 0755) != 0 && !(recursive && errno == EEXIST))
        return throw_fs(ctx, errno, "mkdir", g);
    invalidate_parent(p);
    return MJS_UNDEFINED;
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

MJS_FN(f_readdir)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "scandir", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    if (k == 0)
        return throw_fs(ctx, ENOENT, "scandir", g);
    if (k == 1)
        return throw_fs(ctx, ENOTDIR, "scandir", g);
    DIR *d = opendir(p);
    if (!d)
        return throw_fs(ctx, errno, "scandir", g);
    char **names = NULL;
    int n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 32;
            names = realloc(names, sizeof(char *) * (size_t)cap);
        }
        names[n++] = strdup(de->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(char *), cmp_str);   // Node returns sorted names on most systems
    mjs_val a = mjs_new_array(ctx);
    for (int i = 0; i < n; i++) {
        mjs_set_property_uint32(ctx, a, (uint32_t)i, mjs_new_string(ctx, names[i]));
        free(names[i]);
    }
    free(names);
    return a;
}

MJS_FN(f_unlink)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "unlink", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    if (k == 0)
        return throw_fs(ctx, ENOENT, "unlink", g);
    if (unlink(p) != 0)
        return throw_fs(ctx, errno, "unlink", g);
    invalidate_parent(p);
    return MJS_UNDEFINED;
}

MJS_FN(f_rmdir)
{
    char p[PATH_MAX_], g[PATH_MAX_];
    int k = path_arg(ctx, argc ? argv[0] : MJS_UNDEFINED, "rmdir", p, g, sizeof p);
    if (k < 0)
        return MJS_EXCEPTION;
    if (k == 0)
        return throw_fs(ctx, ENOENT, "rmdir", g);
    if (rmdir(p) != 0)
        return throw_fs(ctx, errno, "rmdir", g);
    invalidate_parent(p);
    mvmz_files_invalidate(p);
    return MJS_UNDEFINED;
}

MJS_FN(f_rename)
{
    char a[PATH_MAX_], ga[PATH_MAX_], b[PATH_MAX_], gb[PATH_MAX_];
    int ka = path_arg(ctx, argc > 0 ? argv[0] : MJS_UNDEFINED, "rename", a, ga, sizeof a);
    if (ka < 0)
        return MJS_EXCEPTION;
    int kb = path_arg(ctx, argc > 1 ? argv[1] : MJS_UNDEFINED, "rename", b, gb, sizeof b);
    if (kb < 0)
        return MJS_EXCEPTION;
    if (ka == 0)
        return throw_fs(ctx, ENOENT, "rename", ga);
    if (rename(a, b) != 0)
        return throw_fs(ctx, errno, "rename", ga);
    invalidate_parent(a);
    invalidate_parent(b);
    return MJS_UNDEFINED;
}

MJS_FN(f_copy)
{
    char a[PATH_MAX_], ga[PATH_MAX_], b[PATH_MAX_], gb[PATH_MAX_];
    int ka = path_arg(ctx, argc > 0 ? argv[0] : MJS_UNDEFINED, "copyfile", a, ga, sizeof a);
    if (ka < 0)
        return MJS_EXCEPTION;
    int kb = path_arg(ctx, argc > 1 ? argv[1] : MJS_UNDEFINED, "copyfile", b, gb, sizeof b);
    if (kb < 0)
        return MJS_EXCEPTION;
    if (ka != 1)
        return throw_fs(ctx, ka ? EISDIR : ENOENT, "copyfile", ga);
    size_t len;
    uint8_t *data = mvmz_read_file(a, &len);
    if (!data)
        return throw_fs(ctx, EIO, "copyfile", ga);
    int fd = open(b, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int bad = fd < 0 || write_all(fd, data, len) != 0;
    int e = errno;
    if (fd >= 0)
        close(fd);
    free(data);
    if (bad)
        return throw_fs(ctx, e, "copyfile", gb);
    invalidate_parent(b);
    return MJS_UNDEFINED;
}

void mvmz_fs_install(mjs_ctx *ctx, mjs_val host)
{
    mjs_set_property_str(ctx, host, "fsStat", mjs_new_function(ctx, f_stat, "fsStat", 1));
    mjs_set_property_str(ctx, host, "fsRead", mjs_new_function(ctx, f_read, "fsRead", 2));
    mjs_set_property_str(ctx, host, "fsWrite", mjs_new_function(ctx, f_write, "fsWrite", 3));
    mjs_set_property_str(ctx, host, "fsMkdir", mjs_new_function(ctx, f_mkdir, "fsMkdir", 2));
    mjs_set_property_str(ctx, host, "fsReaddir", mjs_new_function(ctx, f_readdir, "fsReaddir", 1));
    mjs_set_property_str(ctx, host, "fsUnlink", mjs_new_function(ctx, f_unlink, "fsUnlink", 1));
    mjs_set_property_str(ctx, host, "fsRmdir", mjs_new_function(ctx, f_rmdir, "fsRmdir", 1));
    mjs_set_property_str(ctx, host, "fsRename", mjs_new_function(ctx, f_rename, "fsRename", 2));
    mjs_set_property_str(ctx, host, "fsCopy", mjs_new_function(ctx, f_copy, "fsCopy", 2));
}
