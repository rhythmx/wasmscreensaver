/* Forced into greynetic.c (CFLAGS_greynetic in the Makefile).

   On X11 greynetic fills each rectangle with one of 12 stipple patterns
   in two random colours (FillOpaqueStippled).  jwxyz has no stipples, so
   under HAVE_JWXYZ it draws solid rectangles with a random alpha instead,
   which also takes fewer random() calls and so diverges from X11 from the
   first frame.  Take the X11 path here (drop HAVE_JWXYZ, so DO_STIPPLE is
   on) and do the opaque stipple fill in the hack: the bitmaps are kept
   in memory, the stipple and fill style are taken out of the GC, and each
   XFillRectangle becomes an XImage of background and foreground pixels,
   with the pattern anchored at the window's origin as X's default
   ts_x_origin / ts_y_origin of 0.

   jwxyz's XGCValues has no stipple or fill_style fields, so greynetic.sed
   points greynetic's uses of them at the two variables below. */
#include "screenhack.h"
#undef HAVE_JWXYZ

typedef struct {
  const unsigned char *bits;
  int w, h;
} greynetic_stipple;

static Pixmap greynetic_gcv_stipple;
static int greynetic_gcv_fill_style;
static greynetic_stipple greynetic_stipples[16];
static int greynetic_nstipples;
static const greynetic_stipple *greynetic_cur;
static unsigned long greynetic_fg, greynetic_bg;

/* The "Pixmap" handed back is 1 + an index: it only ever reaches the GC
   functions below. */
static Pixmap
greynetic_bitmap (const char *data, int w, int h)
{
  greynetic_stipple *s = &greynetic_stipples[greynetic_nstipples++];
  s->bits = (const unsigned char *) data;
  s->w = w;
  s->h = h;
  return (Pixmap) (intptr_t) greynetic_nstipples;
}

static void
greynetic_gc (unsigned long mask, XGCValues *v)
{
  if (mask & GCStipple)
    greynetic_cur = &greynetic_stipples[(intptr_t) greynetic_gcv_stipple - 1];
  if (mask & GCForeground) greynetic_fg = v->foreground;
  if (mask & GCBackground) greynetic_bg = v->background;
}

static GC
greynetic_create_gc (Display *dpy, Drawable d, unsigned long mask,
                     XGCValues *v)
{
  greynetic_gc (mask, v);
  return XCreateGC (dpy, d, mask & ~(GCFillStyle | GCStipple), v);
}

static int
greynetic_change_gc (Display *dpy, GC gc, unsigned long mask, XGCValues *v)
{
  greynetic_gc (mask, v);
  return XChangeGC (dpy, gc, mask & ~(GCFillStyle | GCStipple), v);
}

static int
greynetic_fill_rect (Display *dpy, Drawable d, GC gc, int x, int y,
                     unsigned int w, unsigned int h)
{
  const greynetic_stipple *s = greynetic_cur;
  if (!s || !w || !h)
    return XFillRectangle (dpy, d, gc, x, y, w, h);
  XWindowAttributes xgwa;
  XGetWindowAttributes (dpy, d, &xgwa);
  XImage *img = XCreateImage (dpy, xgwa.visual, xgwa.depth, ZPixmap, 0, 0,
                              w, h, 32, 0);
  if (!img) return 0;
  img->data = malloc (img->bytes_per_line * h);
  int stride = (s->w + 7) / 8;
  for (int j = 0; j < (int) h; j++) {
    int sy = ((y + j) % s->h + s->h) % s->h;
    for (int i = 0; i < (int) w; i++) {
      int sx = ((x + i) % s->w + s->w) % s->w;
      Bool on = (s->bits[sy * stride + sx / 8] >> (sx % 8)) & 1;
      XPutPixel (img, i, j, on ? greynetic_fg : greynetic_bg);
    }
  }
  XPutImage (dpy, d, gc, img, 0, 0, x, y, w, h);
  XDestroyImage (img);
  return 0;
}

#define XCreatePixmapFromBitmapData(dpy, d, data, w, h, fg, bg, depth) \
  greynetic_bitmap ((data), (w), (h))
#undef XCreateGC
#define XCreateGC greynetic_create_gc
#define XChangeGC greynetic_change_gc
#define XFillRectangle greynetic_fill_rect
