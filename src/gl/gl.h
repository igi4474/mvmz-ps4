#pragma once
// OpenGL ES 2.0 for the whole runtime. PS4: Piglet, linked directly. PC: loaded at run time through
// EGL (glctx_egl.c); the gl* names are macros for mvmz_gl* function pointers.
#ifdef MVMZ_PS4
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include "gl/gl_funcs.h"
#else
#define GL_GLES_PROTOTYPES 0
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include "gl/gl_funcs.h"
#define MVMZ_GL_DECLARE(name, type) extern type mvmz_##name;
MVMZ_GL_FUNCS(MVMZ_GL_DECLARE)
#undef MVMZ_GL_DECLARE
#endif
