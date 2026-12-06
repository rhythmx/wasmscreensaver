/* Forced into fireworkx.c (CFLAGS_fireworkx in the Makefile).

   At depth 24/32 fireworkx renders straight into its XImage's data as
   bytes B, G, R, x per pixel: the layout of a little-endian X server's
   0x00RRGGBB pixels, without looking at the visual's masks.  The web
   port's jwxyz visual is GL_RGBA (red_mask 0x000000FF, as on Android), so
   red and blue came out swapped (yellow fireworks drawn cyan).  Swap them
   around XPutImage when the visual says red is the low byte, and back
   again: the hack reads the buffer on the next frame. */
#include "screenhack.h"

static void
fireworkx_swap_rb (XImage *img)
{
  if (img->bits_per_pixel != 32 || img->red_mask != 0xFF) return;
  for (int y = 0; y < img->height; y++) {
    unsigned char *p = (unsigned char *) img->data + y * img->bytes_per_line;
    for (int x = 0; x < img->width; x++, p += 4) {
      unsigned char t = p[0]; p[0] = p[2]; p[2] = t;
    }
  }
}

static int
fireworkx_put_image (Display *dpy, Drawable d, GC gc, XImage *img,
                     int sx, int sy, int dx, int dy,
                     unsigned int w, unsigned int h)
{
  fireworkx_swap_rb (img);
  int r = XPutImage (dpy, d, gc, img, sx, sy, dx, dy, w, h);
  fireworkx_swap_rb (img);
  return r;
}
#undef XPutImage
#define XPutImage fireworkx_put_image
