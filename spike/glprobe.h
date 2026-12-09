#pragma once
// Needs a current GL context (src/gl/glctx.h).
void glprobe_info(void);
void glprobe_bench(int width, int height);
// Compiles + links a program once per distinct source pair; logs result, time and (on failure)
// the numbered sources. Returns 1 if ok.
int glprobe_check_program(const char *vs, const char *fs);
extern int glprobe_programs_ok, glprobe_programs_failed;
