/* x11_pixel(): the pixel value a 24-bit X11 TrueColor visual would give
   this jwxyz pixel's colour, 0x00RRGGBB, for hacks that do arithmetic on
   pixel values (see boxfit.sed).  Forced in with CFLAGS_<hack>. */
#include "screenhack.h"

static unsigned long
x11_pixel (Display *dpy, unsigned long pixel)
{
  XColor c;
  c.pixel = pixel;
  XQueryColor (dpy, DefaultColormapOfScreen (DefaultScreenOfDisplay (dpy)), &c);
  return ((unsigned long) (c.red >> 8) << 16) | ((c.green >> 8) << 8) |
         (c.blue >> 8);
}
