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
// memstat.c: memory figures from the kernel (budget, mappings, peaks) and the allocator probe
void mvmz_ps4_mem_budget(const char *who);       // what is available and mapped now, logged
void mvmz_ps4_mem_sample(void);                  // updates the peaks (cheap)
void mvmz_ps4_mem_line(const char *prefix);      // one line: resident peak, flexible in use, mapped
void mvmz_ps4_mem_report_peak(const char *who);  // the line above and the mappings by name
void mvmz_ps4_mem_limit(void);                   // launch.txt mem-limit: map and touch until refused
// jitprobe.c: 1 if code in RWX memory runs (what JSC's JIT needs); logged, guarded by a marker file
int mvmz_ps4_jit_probe(void);
void mvmz_ps4_mem_probe(void);                   // launch.txt mem-probe: mmap/madvise behaviour
// alloc_check.c: libc-allocated memory (strdup, FILE, getline) is mimalloc's; failures (0 = good)
int mvmz_ps4_alloc_check(const char *file);
int mvmz_ps4_mi_option(const char *name, const char *value);   // "purge_delay", "0"
void mvmz_ps4_mi_report(const char *who);                       // mimalloc's committed memory

#ifdef __cplusplus
}
#endif
