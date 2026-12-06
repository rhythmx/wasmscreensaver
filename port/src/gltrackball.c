/* Replaces upstream hacks/glx/gltrackball.c in libxss (same basename, so
   tools/gen-hacklist.py still treats it as common code): that file, built
   without HAVE_ANDROID.

   On Android, gltrackball_rotate() skips its glMultMatrixf() ("crashes in
   the Android emulator when GLSL is in use ... the trackball code is all a
   no-op anyway").  That drops both mouse dragging and the initial tilt that
   many hacks set with gltrackball_reset() (hexstrut, hextrail,
   gravitywell, ...), so the scene was seen face-on instead of tilted.
   Neither reason applies here.  screenhackI.h is included first, with
   HAVE_ANDROID still set, so every header sees the same configuration as
   the rest of the port; gltrackball.c's own include of it is then a no-op.
   Without HAVE_ANDROID, HAVE_MOBILE is off in gltrackball.c and
   current_device_rotation() becomes 0, which is what the web host returns
   anyway. */
#include "screenhackI.h"
#undef HAVE_ANDROID
#include "hacks/glx/gltrackball.c"
