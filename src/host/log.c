#include "host/log.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

static FILE *g_logf;
// the last lines logged, for the launcher's error screen
#define TAIL 12
static char g_tail[TAIL][240];
static int g_tail_n;
static pthread_mutex_t g_tail_lock = PTHREAD_MUTEX_INITIALIZER;

void mvmz_log_open(const char *path)
{
    pthread_mutex_lock(&g_tail_lock);
    if (g_logf) {
        fclose(g_logf);
        g_logf = NULL;
    }
    if (path)
        g_logf = fopen(path, "a");
    pthread_mutex_unlock(&g_tail_lock);
}

void mvmz_vlog(const char *fmt, va_list ap)
{
    char buf[2048];
    vsnprintf(buf, sizeof buf, fmt, ap);
    size_t n = strlen(buf);
    const char *nl = (n && buf[n - 1] == '\n') ? "" : "\n";
    pthread_mutex_lock(&g_tail_lock);
    snprintf(g_tail[g_tail_n % TAIL], sizeof g_tail[0], "%.*s", (int)(n && !*nl ? n - 1 : n), buf);
    g_tail_n++;
    // the writes too, under the lock: on the PS4, lines logged at once from several threads came
    // out spliced and repeated in the log file
    fprintf(stderr, "<mvmz> %s%s", buf, nl);
    fflush(stderr);
    if (g_logf) {
        fprintf(g_logf, "%s%s", buf, nl);
        fflush(g_logf);
    }
    pthread_mutex_unlock(&g_tail_lock);
}

void mvmz_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    mvmz_vlog(fmt, ap);
    va_end(ap);
}

void mvmz_log_tail(char *out, int size, int lines, const char *skip_prefix)
{
    pthread_mutex_lock(&g_tail_lock);
    int have = g_tail_n < TAIL ? g_tail_n : TAIL;
    if (lines > have)
        lines = have;
    int o = 0;
    out[0] = 0;
    for (int i = g_tail_n - lines; i < g_tail_n && o < size - 1; i++) {
        const char *l = g_tail[i % TAIL];
        if (skip_prefix && !strncmp(l, skip_prefix, strlen(skip_prefix)))
            continue;
        o += snprintf(out + o, (size_t)(size - o), "%s\n", l);
    }
    pthread_mutex_unlock(&g_tail_lock);
}
