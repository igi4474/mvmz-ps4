#pragma once
#include <stdint.h>

void mvmz_clock_init(void);          // anchor Date.now() to the real time; call once at startup
uint64_t mvmz_mono_ns(void);         // monotonic, arbitrary origin
double mvmz_mono_ms(void);
int64_t mvmz_date_now_ms(void);      // ms since 1970, never decreases (for Date.now / new Date())
