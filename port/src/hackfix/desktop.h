/* Forced into GL hacks whose HAVE_MOBILE code only changes the layout for
   phones and tablets (CFLAGS_<hack> in the Makefile).

   The port is built as an Android-like target, so upstream's HAVE_MOBILE
   paths are on.  Most of them are needed (no GLU, GLES-only drawing), but
   in these hacks they only resize the scene for a phone screen: cage is
   drawn at 0.7 of its desktop size, circuit and glplanet 2x, cube21 and
   deepstars use bigger cubes and stars, dymaxionmap enlarges the map,
   esper and glcells scale text and cells for a small screen, carousel
   grabs textures at 4x the window size; splitflap and vigilance zoom in,
   splodesic drops a subdivision level, molecule halves its labels,
   starwars stops letterboxing, unknownpleasures fattens lines.  (Some
   HAVE_MOBILE code guards file access, as in molecule: harmless here,
   since no files are configured.)  A web page is a desktop-like
   window, so take the desktop (native X11) paths instead.

   screenhackI.h defines HAVE_MOBILE; include it first, with everything
   else it sets up, then drop HAVE_MOBILE for the hack's own code.  The
   only effect on xlockmore.h is that XSCREENSAVER_LINK also defines the
   unprefixed xscreensaver_function_table, which nothing here uses. */
#include "screenhackI.h"
#undef HAVE_MOBILE
