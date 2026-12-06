# t3d (SED_t3d in the Makefile): on jwxyz upstream turns off FASTDRAW and
# FASTCOPY (balls pre-rendered once and composited with GXandInverted and
# GXor) and maps GXandInverted to GXcopy.  The web port does all of X's
# logic ops (gles1-webgl2.c), so take the X11 path, which draws different
# pixels.  jwxyz.h doesn't name GXandInverted; X's value is 0x4.
16s|^#ifndef HAVE_JWXYZ$|#if 1 /* port: X11 FASTDRAW, FASTCOPY */|
328s|^#ifdef HAVE_JWXYZ$|#ifndef GXandInverted /* port */|
329s|^# define GXandInverted GXcopy .*$|# define GXandInverted 0x4 /* port: X's value */|
