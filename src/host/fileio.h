#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Reads a whole file. Returns malloc'd bytes (NUL-terminated, the NUL not counted) or NULL.
uint8_t *mvmz_read_file(const char *path, size_t *len_out);
int mvmz_file_exists(const char *path);   // 1 file, 2 directory, 0 missing
// Reads one line into buf without its "\n" or "\r\n". 0 a line; 1 a line too long for buf, which is
// skipped whole (buf ""), so its tail is never read as a line of its own; -1 the end of the file.
int mvmz_read_line(FILE *f, char *buf, size_t sz);
// Creates a folder and its missing parents. Returns 0, or -1 (errno set).
int mvmz_mkdir_p(const char *path);
