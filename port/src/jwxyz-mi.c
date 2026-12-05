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
 * lines, which X draws differently from width 1), so CreateGC is wrapped
 * to restore X's default when the caller doesn't set a width.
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

static GC
web_create_gc (Display *dpy, Drawable d, unsigned long mask, XGCValues *gcv)
{
  GC gc = gl_create_gc (dpy, d, mask, gcv);
  if (gc && !(mask & GCLineWidth))
    JWXYZ_VTBL(dpy)->gc_gcv (gc)->line_width = 0;
  return gc;
}

void
jwxyz_web_patch_vtable_mi (Display *dpy)
{
  struct jwxyz_vtbl *vtbl = JWXYZ_VTBL(dpy);
  vtbl->DrawLines = web_draw_lines;
  vtbl->DrawSegments = web_draw_segments;
  vtbl->draw_arc = web_draw_arc;
  if (vtbl->CreateGC != web_create_gc) {
    gl_create_gc = vtbl->CreateGC;
    vtbl->CreateGC = web_create_gc;
  }
}
