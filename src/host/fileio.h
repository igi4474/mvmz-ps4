#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads a whole file. Returns malloc'd bytes (NUL-terminated, the NUL not counted) or NULL.
uint8_t *mvmz_read_file(const char *path, size_t *len_out);
int mvmz_file_exists(const char *path);   // 1 file, 2 directory, 0 missing
// Creates a folder and its missing parents. Returns 0, or -1 (errno set).
int mvmz_mkdir_p(const char *path);
