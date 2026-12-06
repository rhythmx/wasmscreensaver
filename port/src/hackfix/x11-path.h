/* Forced into hacks that draw differently under HAVE_JWXYZ than on X11
   for no reason that holds here (CFLAGS_<hack> in the Makefile):

   cynosure: under jwxyz, shadows are the box colour at 47% alpha over
     whatever is below; on X11 they are opaque, the box colour at 40% value.
     jwxyz can draw the X11 version as it is.

   Pull in the headers the hack includes (their include guards make its own
   #includes no-ops), then drop HAVE_JWXYZ for the rest of the file. */
#include "screenhack.h"
#undef HAVE_JWXYZ
