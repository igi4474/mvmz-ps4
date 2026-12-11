#pragma once
// PS4 platform glue: the real main() lives in ps4main.c and calls mvmz_app_main().
#define MVMZ_PS4_DATA "/data/mvmz-ps4"     // the only place we write to

#ifdef __cplusplus
extern "C" {
#endif

void mvmz_ps4_klog(const char *line);           // one line to klog (sceKernelDebugOutText)
void mvmz_ps4_notify(const char *msg);           // system notification popup + klog
__attribute__((noreturn)) void mvmz_ps4_exit(int status);   // LoadExec("EXIT")
void mvmz_ps4_relaunch(void);   // LoadExec("/app0/eboot.bin"): starts the app again; returns only on failure
const char *mvmz_ps4_modules_dir(void);          // Piglet/Shacc module folder, or NULL
int mvmz_app_main(int argc, char **argv);        // the program, provided by the app

#ifdef __cplusplus
}
#endif
