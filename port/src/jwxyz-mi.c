/* X11 lines and arcs drawn as the X server draws them.
 *
 * jwxyz-gl.c draws lines and arcs with GL primitives: zero-width lines as
 * GL_LINES, wide lines only in XDrawLine/single-segment XDrawSegments (as
 * a parallelogram, without caps or joins; XDrawLines and multi-segment
 * XDrawSegments ignore line_width), arcs as polylines/triangle strips
 * through sampled points.  Hacks that use line widths (juggle, lisa,
 * lmorph, pacman's walls, ...) came out with 1-pixel lines, and arcs and
 * thin lines missed or added pixels along their length compared with X.
 *
 * Here XDrawLines, XDrawSegments, XDrawArc(s) and XFillArc(s) run the
 * X server's own rasterizers (mi-glue.c over third_party/xserver-mi):
 * fb's Bresenham for zero-width lines, miWideLine for wide lines with
 * their caps and joins, miPolyArc / miPolyFillArc for arcs.  The spans
 * they produce are merged into rectangles and drawn with the vtable's
 * fill_rects, the path XFillRectangles takes, so GC function, clip mask
 * and color handling are shared with everything else.
 *
 * jwxyz's GCs start with line_width 1 where X's start at 0 (zero-width
 * lines, which X draws differently from width 1), and with no font where
 * X's have "fixed", so CreateGC is wrapped to give them X's defaults.
 */

#include <stdlib.h>
#include <string.h>

#include "jwxyzI.h"
#include "jwzglesI.h"
#include "jwxyz-web.h"
#include "xss-mi.h"

typedef struct {
  Display *dpy;
  Drawable d;
  GC gc;
  XRectangle *rects;
  size_t n, cap;
  unsigned long pixel;
} mi_ctx;

static int
cmp_rect (const void *a, const void *b)
{
  const XRectangle *ra = a, *rb = b;
  if (ra->x != rb->x) return ra->x - rb->x;
  if (ra->width != rb->width) return ra->width - rb->width;
  return ra->y - rb->y;
}

static void
mi_flush (mi_ctx *c)
{
  if (!c->n) return;
  /* Stack spans with the same x and width on consecutive rows into
     taller rectangles: fewer vertices for vertical runs and wide lines. */
  qsort (c->rects, c->n, sizeof(*c->rects), cmp_rect);
  size_t out = 0;
  for (size_t i = 0; i < c->n; i++) {
    XRectangle *r = &c->rects[i];
    if (out) {
      XRectangle *p = &c->rects[out - 1];
      if (p->x == r->x && p->width == r->width &&
          p->y + p->height == r->y) {
        p->height++;
        continue;
      }
    }
    c->rects[out++] = *r;
  }
  JWXYZ_VTBL(c->dpy)->fill_rects (c->dpy, c->d, c->gc, c->rects, out,
                                  c->pixel);
  c->n = 0;
}

static void
mi_spans (void *closure, int n, const short *xy, const int *widths,
          unsigned long pixel)
{
  mi_ctx *c = closure;
  if (c->n && pixel != c->pixel)
    mi_flush (c);
  c->pixel = pixel;
  for (int i = 0; i < n; i++) {
    if (widths[i] <= 0) continue;
    if (c->n == c->cap) {
      c->cap = c->cap ? c->cap * 2 : 256;
      c->rects = realloc (c->rects, c->cap * sizeof(*c->rects));
    }
    XRectangle *r = &c->rects[c->n++];
    r->x = xy[2 * i];
    r->y = xy[2 * i + 1];
    r->width = widths[i];
    r->height = 1;
  }
}

static void
mi_begin (mi_ctx *c, xss_mi_target *t, Display *dpy, Drawable d, GC gc)
{
  XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  const XRectangle *frame = jwxyz_frame (d);
  memset (c, 0, sizeof(*c));
  c->dpy = dpy;
  c->d = d;
  c->gc = gc;

  memset (t, 0, sizeof(*t));
  t->width = frame->width;
  t->height = frame->height;
  t->function = gcv->function;
  t->line_width = gcv->line_width;
  t->line_style = LineSolid;   /* XSetLineAttributes asserts this */
  t->cap_style = gcv->cap_style;
  t->join_style = gcv->join_style;
  t->arc_mode = 1;             /* ArcPieSlice: jwxyz has no XSetArcMode */
  t->fg = gcv->foreground;
  t->bg = gcv->background;
  t->fill_spans = mi_spans;
  t->closure = c;
}

static void
mi_end (mi_ctx *c)
{
  mi_flush (c);
  free (c->rects);
}

static int
web_draw_lines (Display *dpy, Drawable d, GC gc, XPoint *points, int count,
                int mode)
{
  mi_ctx c;
  xss_mi_target t;
  mi_begin (&c, &t, dpy, d, gc);
  xss_mi_poly_line (&t, mode, count, points);
  mi_end (&c);
  return 0;
}

static int
web_draw_segments (Display *dpy, Drawable d, GC gc, XSegment *segments,
                   int count)
{
  mi_ctx c;
  xss_mi_target t;
  mi_begin (&c, &t, dpy, d, gc);
  xss_mi_poly_segment (&t, count, segments);
  mi_end (&c);
  return 0;
}

static int
web_draw_arc (Display *dpy, Drawable d, GC gc, int x, int y,
              unsigned int width, unsigned int height,
              int angle1, int angle2, Bool fill_p)
{
  /* The protocol's xArc: 16-bit fields, as XArc. */
  XArc arc;
  arc.x = x;
  arc.y = y;
  arc.width = width;
  arc.height = height;
  arc.angle1 = angle1;
  arc.angle2 = angle2;

  mi_ctx c;
  xss_mi_target t;
  mi_begin (&c, &t, dpy, d, gc);
  if (fill_p)
    xss_mi_poly_fill_arc (&t, 1, &arc);
  else
    xss_mi_poly_arc (&t, 1, &arc);
  mi_end (&c);
  return 0;
}

static GC (*gl_create_gc) (Display *, Drawable, unsigned long, XGCValues *);

/* X gives every new GC the server's default font, "fixed"; jwxyz leaves it
   NULL, and text drawn with such a GC (juggle's pattern names) comes out
   as nothing.  One copy is loaded and shared, refcounted as XSetFont does. */
static Font default_font;

static GC
web_create_gc (Display *dpy, Drawable d, unsigned long mask, XGCValues *gcv)
{
  GC gc = gl_create_gc (dpy, d, mask, gcv);
  if (!gc) return gc;
  XGCValues *v = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  if (!(mask & GCLineWidth))
    v->line_width = 0;
  if (!v->font) {
    if (!default_font)
      default_font = XLoadFont (dpy, "fixed");
    if (default_font)
      XSetFont (dpy, gc, default_font);
  }
  return gc;
}

/* GC functions that X applies pixel by pixel in drawing order: a pixel
 * drawn twice with GXxor goes back to what it was.  jwxyz-gl.c queues
 * drawing and sends it as one GL draw, and the logic op emulation
 * (gles1-webgl2.c) combines every fragment with the framebuffer as it was
 * before that draw, so overlapping pixels within one batch were combined
 * once (munch's XOR points kept pixels that should have cancelled).  For
 * the functions where drawing twice differs from drawing once, keep a map
 * of the pixels queued since the last flush and flush before a rectangle
 * or point lands on one again.  The map is reset only by our own flushes,
 * so it may flush more often than needed, never less.
 *
 * The other functions (GXor, GXand, ...) are idempotent: drawing a pixel
 * twice in the same colour is drawing it once, but in another colour it
 * isn't (bouboule's red and blue stars, drawn with GXor, must come out
 * magenta where they overlap).  So the map holds a small index of the
 * colour each pixel was queued in, and for these a hit only flushes when
 * the colour differs.  GXcopy needs nothing: GL draws in order. */

static Bool
order_matters (int function)
{
  /* jwxyz.h names only some of the functions; the values are X's. */
  switch (function) {
  case 0x2:   /* GXandReverse */
  case 0x6:   /* GXxor */
  case 0x8:   /* GXnor */
  case 0x9:   /* GXequiv */
  case 0xa:   /* GXinvert */
  case 0xb:   /* GXorReverse */
  case 0xe:   /* GXnand */
    return True;
  default:
    return False;   /* drawing twice == drawing once */
  }
}

static struct {
  Drawable d;
  int w, h;
  unsigned char *bits;          /* 0, or 1 + index into pixels[] */
  unsigned long pixels[255];
  int npixels;
  int tag;                      /* this draw's: 0 = any hit conflicts */
} queued;

/* Marks the rectangle; returns True if it hit a pixel already marked with
   another tag (any tag, if queued.tag is 0). */
static Bool
mark_rect (int x, int y, int w, int h)
{
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > queued.w) w = queued.w - x;
  if (y + h > queued.h) h = queued.h - y;
  if (w <= 0 || h <= 0) return False;
  int tag = queued.tag ? queued.tag : 1;
  for (int j = 0; j < h; j++) {
    unsigned char *p = queued.bits + (size_t) (y + j) * queued.w + x;
    for (int i = 0; i < w; i++)
      if (p[i] && (!queued.tag || p[i] != tag)) return True;
  }
  for (int j = 0; j < h; j++)
    memset (queued.bits + (size_t) (y + j) * queued.w + x, tag, w);
  return False;
}

static Bool
track_drawable (Drawable d)
{
  const XRectangle *frame = jwxyz_frame (d);
  if (queued.d != d || queued.w != frame->width ||
      queued.h != frame->height) {
    free (queued.bits);
    queued.d = d;
    queued.w = frame->width;
    queued.h = frame->height;
    queued.bits = calloc ((size_t) queued.w * queued.h, 1);
  }
  return queued.bits != NULL;
}

static void
flush_queued (Display *dpy)
{
  jwxyz_gl_flush (dpy);
  memset (queued.bits, 0, (size_t) queued.w * queued.h);
  queued.npixels = 0;
}

/* Sets queued.tag for drawing with this GC and pixel; False if the GC's
   function needs no tracking (or the map can't be had). */
static Bool
begin_tracking (Display *dpy, Drawable d, GC gc, unsigned long pixel)
{
  int function = gc ? JWXYZ_VTBL(dpy)->gc_gcv (gc)->function : GXcopy;
  if (function == GXcopy || !track_drawable (d))
    return False;
  if (order_matters (function)) {
    queued.tag = 0;
    return True;
  }
  int i;
  for (i = 0; i < queued.npixels; i++)
    if (queued.pixels[i] == pixel) break;
  if (i == queued.npixels) {
    if (i == 255) {
      flush_queued (dpy);
      i = 0;
    }
    queued.pixels[i] = pixel;
    queued.npixels = i + 1;
  }
  queued.tag = i + 1;
  return True;
}

static void (*gl_fill_rects) (Display *, Drawable, GC, const XRectangle *,
                              unsigned long, unsigned long);

static void
web_fill_rects (Display *dpy, Drawable d, GC gc, const XRectangle *rects,
                unsigned long n, unsigned long pixel)
{
  if (!begin_tracking (dpy, d, gc, pixel)) {
    gl_fill_rects (dpy, d, gc, rects, n, pixel);
    return;
  }
  unsigned long start = 0;
  for (unsigned long i = 0; i < n; i++) {
    const XRectangle *r = &rects[i];
    if (mark_rect (r->x, r->y, r->width, r->height)) {
      if (i > start)
        gl_fill_rects (dpy, d, gc, rects + start, i - start, pixel);
      flush_queued (dpy);
      mark_rect (r->x, r->y, r->width, r->height);
      start = i;
    }
  }
  if (n > start)
    gl_fill_rects (dpy, d, gc, rects + start, n - start, pixel);
}

static int (*gl_draw_points) (Display *, Drawable, GC, XPoint *, int, int);

static int
web_draw_points (Display *dpy, Drawable d, GC gc, XPoint *points, int count,
                 int mode)
{
  if (!begin_tracking (dpy, d, gc, JWXYZ_VTBL(dpy)->gc_gcv (gc)->foreground))
    return gl_draw_points (dpy, d, gc, points, count, mode);

  int start = 0, x = 0, y = 0, x0 = 0, y0 = 0;
  for (int i = 0; i < count; i++) {
    if (mode == CoordModePrevious && i) { x += points[i].x; y += points[i].y; }
    else { x = points[i].x; y = points[i].y; }
    if (i == start) { x0 = x; y0 = y; }
    if (mark_rect (x, y, 1, 1)) {
      if (i > start) {
        /* Re-anchor a CoordModePrevious run at its absolute start. */
        XPoint p0 = points[start];
        points[start].x = x0; points[start].y = y0;
        gl_draw_points (dpy, d, gc, points + start, i - start, mode);
        points[start] = p0;
      }
      flush_queued (dpy);
      mark_rect (x, y, 1, 1);
      start = i;
      x0 = x; y0 = y;
    }
  }
  if (count > start) {
    XPoint p0 = points[start];
    points[start].x = x0; points[start].y = y0;
    gl_draw_points (dpy, d, gc, points + start, count - start, mode);
    points[start] = p0;
  }
  return 0;
}

void
jwxyz_web_patch_vtable_mi (Display *dpy)
{
  struct jwxyz_vtbl *vtbl = JWXYZ_VTBL(dpy);
  if (vtbl->fill_rects != web_fill_rects) {
    gl_fill_rects = vtbl->fill_rects;
    vtbl->fill_rects = web_fill_rects;
  }
  if (vtbl->DrawPoints != web_draw_points) {
    gl_draw_points = vtbl->DrawPoints;
    vtbl->DrawPoints = web_draw_points;
  }
  vtbl->DrawLines = web_draw_lines;
  vtbl->DrawSegments = web_draw_segments;
  vtbl->draw_arc = web_draw_arc;
  if (vtbl->CreateGC != web_create_gc) {
    gl_create_gc = vtbl->CreateGC;
    vtbl->CreateGC = web_create_gc;
  }
}
