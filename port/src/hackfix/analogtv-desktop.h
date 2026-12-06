/* Forced into analogtv hacks whose HAVE_MOBILE code only adapts them to
   phone screens (CFLAGS_<hack> in the Makefile), as desktop.h does for GL
   hacks.

   filmleader: on mobile it draws its leader at the screen's aspect ratio
   instead of 16:9 (a 320x200 window squashes the circle differently) and
   picks darker text and trace colours.  A web page is a desktop-like
   window, so take the X11 paths.

   analogtv.h defines HAVE_MOBILE again on Android, so include it here
   with everything it pulls in, then drop HAVE_MOBILE.  Its defaults
   (ANALOGTV_DEF_BRIGHTNESS/CONTRAST) keep the mobile values the rest of
   the port uses for analogtv hacks; test/hacks.json gives native the same,
   as for pong and m6502. */
#include "screenhack.h"
#include "analogtv.h"
#undef HAVE_MOBILE
