/* Forced into GL hacks (CFLAGS_<hack> in the Makefile) that skip their
   sphere-mapped textures under HAVE_JWZGLES ("No SPHERE_MAP yet"):
   blocktube's environment-mapped blocks, flyingtoasters' chrome toasters
   (it turns off all its textures).  Our GLES 1 emulation does glTexGen,
   including GL_SPHERE_MAP (gles1-webgl2.c, routed from jwzgles by
   src/jwzgles-fixes.c), so take the desktop paths.

   Include screenhackI.h first, with HAVE_JWZGLES still set, so that
   jwzgles.h's glFoo -> jwzgles_glFoo macros are in place; then drop
   HAVE_JWZGLES for the hack's own #ifdefs, which in these hacks only
   guard the texture setup. */
#include "screenhackI.h"
#undef HAVE_JWZGLES
