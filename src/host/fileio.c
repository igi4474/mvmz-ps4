#include "host/fileio.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

uint8_t *mvmz_read_file(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    // 64 KB stdio buffer: unbuffered small reads cost a kernel call each on PS4 (mkxp-z lesson)
    setvbuf(f, NULL, _IOFBF, 64 * 1024);
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    uint8_t *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[size] = 0;
    if (len_out)
        *len_out = (size_t)size;
    return buf;
}

int mvmz_file_exists(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return S_ISDIR(st.st_mode) ? 2 : 1;
}
