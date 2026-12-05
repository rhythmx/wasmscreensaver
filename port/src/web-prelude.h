/* Force-included ahead of every translation unit (see Makefile).
   Fills small gaps between what upstream expects from Android's bionic
   and GLES headers and what Emscripten's libc and GLES headers provide. */
#ifndef WASMSS_WEB_PRELUDE_H
#define WASMSS_WEB_PRELUDE_H

#include <sys/time.h>   /* bionic pulls this in implicitly; fps.c needs it */

/* GLES 2+ entry points that jwzgles.c calls but GLES/gl.h (1.x) lacks.
   WebGL provides them all. */
void glUseProgram (unsigned int program);
void glBlendColor (float r, float g, float b, float a);
void glBlendEquation (unsigned int mode);

#endif
