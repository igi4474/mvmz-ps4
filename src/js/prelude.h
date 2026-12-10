#pragma once
#include <stddef.h>

// The JS half of the browser environment (src/dom/*.js, src/nwjs/nwjs.js, ...), embedded at build
// time by cmake/embed-js.cmake, in load order. Terminated by a NULL name.
typedef struct {
    const char *name;
    const char *src;
    size_t len;
} MvmzPreludeFile;

extern const MvmzPreludeFile mvmz_prelude_files[];
