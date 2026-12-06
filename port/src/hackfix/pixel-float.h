/* Forced into binaryring.c and binaryhorizon.c (CFLAGS_<hack> in the
   Makefile).

   These hacks keep a pixel value in a `float color` field and pass it
   around as an `int`.  Under HAVE_JWXYZ, their rgb2point() packs pixels
   as jwxyz does, 0xFFRRGGBB; a float can't hold that (24-bit mantissa),
   and converting it back to int overflows, so every particle is drawn in
   a wrong, mostly black colour (on macOS and Android too).  On X11 the
   pixel is 0x00RRGGBB, which survives the round trip.

   So take the X11 path for the rest of the file: pull in the headers it
   includes (their include guards make its own #includes no-ops), then
   drop HAVE_JWXYZ, so rgb2point() and point2rgb() use 0x00RRGGBB.  The
   opaque alpha jwxyz wants is put back as each pixel goes into the
   XImage. */
#include "screenhack.h"
#include "colors.h"
#include "hsv.h"
#undef HAVE_JWXYZ
#define XPutPixel(img, x, y, pixel) \
  XPutPixel ((img), (x), (y), (pixel) | 0xFF000000UL)
