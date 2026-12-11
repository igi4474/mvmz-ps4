// PS4 entry point. Adapted from mkxp-z-ps4's src/ps4/ps4.cpp (GPL-2.0-or-later): load
// SystemService first (LoadExec lives there), send stdout/stderr to klog line by line, end every
// exit path in LoadExec("EXIT") (crt1 and libc call exit(); the final link --wraps exit/_exit/
// _Exit to us), and create /data/mvmz-ps4.
#include "platform/ps4/ps4.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <orbis/libkernel.h>
#include <orbis/Sysmodule.h>
#include <orbis/SystemService.h>

void mvmz_ps4_klog(const char *line)
{
    // sceKernelDebugOutText truncates long writes; send long lines in pieces.
    char buf[960];
    size_t n = strlen(line);
    size_t off = 0;
    do {
        size_t chunk = n - off > sizeof buf - 2 ? sizeof buf - 2 : n - off;
        memcpy(buf, line + off, chunk);
        buf[chunk] = '\n';
        buf[chunk + 1] = 0;
        sceKernelDebugOutText(0, buf);
        off += chunk;
    } while (off < n);
}

void mvmz_ps4_notify(const char *msg)
{
    char line[600];
    snprintf(line, sizeof line, "<mvmz> NOTIFY %s", msg);
    mvmz_ps4_klog(line);
    OrbisNotificationRequest req;
    memset(&req, 0, sizeof req);
    req.type = NotificationRequest;
    req.targetId = -1;
    strncpy(req.message, msg, sizeof req.message - 1);
    sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}

void mvmz_ps4_exit(int status)
{
    static volatile int exiting;
    if (!exiting) {
        exiting = 1;
        char line[64];
        snprintf(line, sizeof line, "<mvmz> exit(%d)", status);
        mvmz_ps4_klog(line);
        fflush(stdout);
        fflush(stderr);
        usleep(200 * 1000);   // let the stdio pump reach klog
        sceSystemServiceLoadExec("EXIT", NULL);
    }
    for (;;)
        sleep(1);
}

void mvmz_ps4_relaunch(void)
{
    mvmz_ps4_klog("<mvmz> relaunch");
    fflush(stdout);
    fflush(stderr);
    usleep(200 * 1000);
    int rc = sceSystemServiceLoadExec("/app0/eboot.bin", NULL);
    char line[64];
    snprintf(line, sizeof line, "<mvmz> relaunch failed: %d", rc);
    mvmz_ps4_klog(line);
}

__attribute__((noreturn)) void __wrap_exit(int status) { mvmz_ps4_exit(status); }
__attribute__((noreturn)) void __wrap__exit(int status) { mvmz_ps4_exit(status); }
__attribute__((noreturn)) void __wrap__Exit(int status) { mvmz_ps4_exit(status); }

// stdout + stderr -> klog, one line at a time
static int g_pipe[2] = {-1, -1};

static void *pump_thread(void *arg)
{
    (void)arg;
    char line[900];
    size_t n = 0;
    char c;
    while (read(g_pipe[0], &c, 1) == 1) {
        if (c == '\n' || n == sizeof line - 1) {
            line[n] = 0;
            mvmz_ps4_klog(line);
            n = 0;
        } else if (c != '\r') {
            line[n++] = c;
        }
    }
    return NULL;
}

static void capture_stdio(void)
{
    if (pipe(g_pipe) != 0 || dup2(g_pipe[1], 1) < 0 || dup2(g_pipe[1], 2) < 0) {
        char line[80];
        snprintf(line, sizeof line, "<mvmz> stdio capture failed (errno %d)", errno);
        mvmz_ps4_klog(line);
        return;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    pthread_t t;
    pthread_create(&t, NULL, pump_thread, NULL);
}

int main(int argc, char **argv)
{
    int rc = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE);
    char line[128];
    snprintf(line, sizeof line, "<mvmz> mvmz-ps4 starting (SystemService module: 0x%x)", rc);
    mvmz_ps4_klog(line);
    capture_stdio();
    mkdir(MVMZ_PS4_DATA, 0777);
    static char *args[] = {"/app0/eboot.bin", NULL};
    rc = mvmz_app_main(1, args);
    mvmz_ps4_exit(rc);
}
