#pragma once
#include <stdarg.h>

// Log to stderr (PS4: ends up in klog) and, if opened, to a log file.
void mvmz_log_open(const char *path);   // NULL closes
void mvmz_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void mvmz_vlog(const char *fmt, va_list ap);
