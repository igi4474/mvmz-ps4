#include "host/log.h"

#include <stdio.h>
#include <string.h>

static FILE *g_logf;

void mvmz_log_open(const char *path)
{
    if (g_logf) {
        fclose(g_logf);
        g_logf = NULL;
    }
    if (path)
        g_logf = fopen(path, "a");
}

void mvmz_vlog(const char *fmt, va_list ap)
{
    char buf[2048];
    vsnprintf(buf, sizeof buf, fmt, ap);
    size_t n = strlen(buf);
    const char *nl = (n && buf[n - 1] == '\n') ? "" : "\n";
    fprintf(stderr, "<mvmz> %s%s", buf, nl);
    fflush(stderr);
    if (g_logf) {
        fprintf(g_logf, "%s%s", buf, nl);
        fflush(g_logf);
    }
}

void mvmz_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    mvmz_vlog(fmt, ap);
    va_end(ap);
}
