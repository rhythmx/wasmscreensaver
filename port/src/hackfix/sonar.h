/* Forced into sonar (CFLAGS_sonar in the Makefile).

   sonar skips its "glass" (the translucent face of the scope, drawn over
   the grid) under HAVE_ANDROID, because alpha blending didn't work there.
   It works here, and native draws it, so build sonar's sources without
   HAVE_ANDROID.  Headers whose types depend on it (xlockmoreI.h for
   ModeInfo, texfont.h via xft.h) are included first, so the ABI with
   libxss is unchanged.  The other HAVE_ANDROID code is a setuid(getuid())
   privilege drop, which aborts on failure and fails in Emscripten, so it
   is made a no-op; and ICMP code that HAVE_ICMP (unset) compiles out. */
#include <unistd.h>
#include "xlockmoreI.h"
#include "texfont.h"
#undef HAVE_ANDROID
#define setuid(uid) 0
