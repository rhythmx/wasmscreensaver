/* Forced into upstream's hacks/glx/gltrackball.c (LIBCFLAGS_gltrackball
   in the Makefile).

   gltrackball_rotate() skips its glMultMatrixf() under HAVE_ANDROID ("this
   crashes in the Android emulator when GLSL is in use", and Android has no
   way to interact with a hack anyway).  That made the trackball a no-op:
   mouse drags did nothing here, and every hack that sets an initial view
   with gltrackball_reset() -- vigilance and winduprobot tilt their floor,
   lavalite, skulloop, unicrud, ... -- was drawn untilted.  The browser has
   a mouse and no such crash, so take the desktop path.  screenhackI.h
   (include-guarded) is pulled in first so the GL headers it picks for
   Android are unaffected; only gltrackball.c's own test sees the change. */
#include "screenhackI.h"
#undef HAVE_ANDROID
