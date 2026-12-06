/* Fixes to upstream's jwxyz-gl.c, which is used read-only.
 *
 * Xlib calls like XFillPolygon and XPutImage are macros that call through
 * the display's vtable (JWXYZ_VTBL), so jwxyz_web_patch_vtable() points a
 * few entries here; these do their part and hand the rest to jwxyz-gl.c.
 *
 * XFillPolygon
 *
 * jwxyz-gl.c fills Convex polygons as triangle fans, has a partial ear
 * clipper for Nonconvex ones (it drops the last point and ignores
 * CoordModePrevious), and asserts on Complex ones ("(TODO) Unimplemented
 * shape"); Android has the same gap.  Here every shape is scan converted
 * as the X server does (mi/mipolygen.c, miFillGeneralPoly; miFillConvexPoly
 * gives the same pixels for convex shapes): for each scanline y,
 * every non-horizontal edge whose half-open y range [ymin, ymax) holds y
 * crosses it at x = ceil(exact intersection); spans run from one crossing
 * up to, not including, the next, chosen by the GC's fill rule (EvenOddRule
 * or WindingRule).  So a pixel is filled when its sample point (x, y) is
 * inside the polygon, with left and top edges inside and right and bottom
 * edges outside.  This matches Xvfb pixel for pixel on random
 * self-intersecting polygons; GL's triangle fans sample pixel centers half
 * a pixel away and miss or add pixels along every edge, which made
 * triangle, demon and erase.c's wipes visibly differ from native.  The spans go out as rectangles through the
 * vtable's fill_rects, the same queued path XFillRectangles takes, so GC
 * function, clip mask and color handling are shared with everything else.
 * Identical rows of spans are merged into taller rectangles.
 *
 * XPutImage
 *
 * jwxyz-gl.c clips the destination only on the right and bottom, with
 * mixed signed/unsigned arithmetic.  Images placed partly or wholly above
 * the top edge come out as vertical streaks down the drawable (bsod's
 * MacsBug mode draws glyphs at negative y).  Clip the left and top edges
 * first, as X does (for 1bpp images, in whole bytes only).
 *
 * XDrawLines, XDrawSegments (and so XDrawLine, XDrawRectangle)
 *
 * With line_width >= 1, X draws lines with miWideLine: filled polygons
 * with caps and joins (see miwideline.c).  jwxyz-gl.c draws them as
 * 1-pixel GL lines, or a bare parallelogram for a single segment.  Lines
 * with line_width >= 1 go to the X server's code here; its spans come
 * back through jwxyz_mi_fill_spans() and go out as rectangles.
 *
 * Zero-width lines are GL lines in jwxyz-gl.c, which leave out the last
 * pixel (jwxyz-gl.c adds it back only for XDrawLines) and break ties
 * between two equally near pixels their own way.  X draws them with
 * Bresenham's algorithm, as fb does it (fbbits.h POLYLINE / POLYSEGMENT,
 * fbseg.c): ties go to the major axis in octants 2 to 5 (mi's default
 * zero-line bias), the last point is drawn unless CapNotLast, and a
 * closed polyline doesn't draw its first point twice.  That is done here,
 * and the pixels go out through the vtable's DrawPoints, one GL point
 * each.  euler2d and ccurve were off by a pixel at many line ends.
 *
 * XDrawArc(s), XFillArc(s)
 *
 * jwxyz-gl.c draws arcs as GL strips through points on the ellipse, which
 * put edge pixels on other sides of the outline than X does, and its wide
 * arcs have no caps or joins.  All arcs go to the X server's code instead
 * (miarc.c), like wide lines.
 *
 * Logic ops (GC functions other than GXcopy)
 *
 * jwxyz-gl.c queues rectangles, with a colour per vertex, and draws them
 * in one call; gles1-webgl2.c does logic ops in the shader against a copy
 * of the framebuffer taken before the call.  So overlapping primitives in
 * one call don't see each other: bouboule's red and blue stars, drawn with
 * GXor, came out red or blue where X makes them magenta.  Flush the queue
 * before a rectangle fill that overlaps one already queued, unless the
 * function is idempotent (GXor, GXand, ...) and the colour is the same:
 * then drawing twice is drawing once.
 *
 * XCreateGC
 *
 * jwxyz's default line_width is 1, X's is 0 (thin lines).  The two looked
 * the same in jwxyz-gl.c, but no longer do now that width 1 means a wide
 * line, so new GCs get X's default.
 */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "jwxyzI.h"
#include "jwzglesI.h"
#include "jwxyz-web.h"

typedef struct {
  int ymin, ymax;        /* scanlines ymin <= y < ymax */
  int x0, y0;            /* top end point */
  int64_t dx;            /* bottom.x - top.x */
  int dy;                /* bottom.y - top.y, > 0 */
  int dir;               /* +1 if the edge runs downward, -1 upward */
  int x;                 /* crossing on the current scanline */
} edge;

static int
cmp_edge_ymin (const void *a, const void *b)
{
  const edge *ea = a, *eb = b;
  return ea->ymin - eb->ymin;
}

/* ceil (a / b) for b > 0. */
static int64_t
ceil_div (int64_t a, int64_t b)
{
  return a >= 0 ? (a + b - 1) / b : -((-a) / b);
}

static void
flush_rows (Display *dpy, Drawable d, GC gc, XRectangle **rects,
            size_t *nrects, size_t *cap, const int *xs, int nxs,
            int y0, int h, int width)
{
  for (int i = 0; i + 1 < nxs; i += 2) {
    int x1 = xs[i], x2 = xs[i + 1];
    if (x1 < 0) x1 = 0;
    if (x2 > width) x2 = width;
    if (x2 <= x1) continue;
    if (*nrects == *cap) {
      *cap = *cap ? *cap * 2 : 64;
      *rects = realloc (*rects, *cap * sizeof(**rects));
    }
    XRectangle *r = &(*rects)[(*nrects)++];
    r->x = x1;
    r->y = y0;
    r->width = x2 - x1;
    r->height = h;
  }
}

static int
web_fill_polygon (Display *dpy, Drawable d, GC gc,
                  XPoint *points, int npoints, int shape, int mode)
{
  if (npoints < 3)
    return 0;

  XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  Bool winding_p = gcv->fill_rule == WindingRule;
  const XRectangle *frame = jwxyz_frame (d);
  int width = frame->width, height = frame->height;

  /* Absolute coordinates; ints, so CoordModePrevious can't wrap. */
  int *px = malloc (2 * npoints * sizeof(int));
  edge *edges = malloc (npoints * sizeof(edge));
  edge **active = malloc (npoints * sizeof(edge *));
  int *xs = malloc (2 * npoints * sizeof(int));     /* this row's spans */
  int *pxs = malloc (2 * npoints * sizeof(int));    /* pending row's */
  XRectangle *rects = NULL;
  size_t nrects = 0, rcap = 0;
  if (!px || !edges || !active || !xs || !pxs)
    goto DONE;

  int ax = 0, ay = 0;
  for (int i = 0; i < npoints; i++) {
    if (mode == CoordModePrevious && i) {
      ax += points[i].x;
      ay += points[i].y;
    } else {
      ax = points[i].x;
      ay = points[i].y;
    }
    px[2 * i] = ax;
    px[2 * i + 1] = ay;
  }

  /* The polygon is closed implicitly: the last point joins the first. */
  int nedges = 0;
  int ylo = height, yhi = 0;
  for (int i = 0; i < npoints; i++) {
    int j = (i + 1) % npoints;
    int xa = px[2 * i], ya = px[2 * i + 1];
    int xb = px[2 * j], yb = px[2 * j + 1];
    if (ya == yb)
      continue;          /* horizontal edges cross no scanline */
    edge *e = &edges[nedges++];
    if (ya < yb) {
      e->x0 = xa; e->y0 = ya; e->dx = xb - xa; e->dy = yb - ya;
      e->dir = 1;
    } else {
      e->x0 = xb; e->y0 = yb; e->dx = xa - xb; e->dy = ya - yb;
      e->dir = -1;
    }
    e->ymin = e->y0;
    e->ymax = e->y0 + e->dy;
    if (e->ymin < ylo) ylo = e->ymin;
    if (e->ymax > yhi) yhi = e->ymax;
  }
  if (ylo < 0) ylo = 0;
  if (yhi > height) yhi = height;
  if (!nedges || ylo >= yhi)
    goto DONE;

  qsort (edges, nedges, sizeof(*edges), cmp_edge_ymin);

  int next = 0, nactive = 0;
  int npxs = -1, prow = 0, prows = 0;   /* pending run of equal rows */

  for (int y = ylo; y < yhi; y++) {
    /* Drop finished edges, add starting ones. */
    int k = 0;
    for (int i = 0; i < nactive; i++)
      if (active[i]->ymax > y)
        active[k++] = active[i];
    nactive = k;
    while (next < nedges && edges[next].ymin <= y) {
      if (edges[next].ymax > y)
        active[nactive++] = &edges[next];
      next++;
    }

    /* Crossings, sorted by x (insertion sort: nearly sorted row to row). */
    for (int i = 0; i < nactive; i++) {
      edge *e = active[i];
      e->x = e->x0 + (int) ceil_div ((int64_t) (y - e->y0) * e->dx, e->dy);
      for (int j = i; j > 0 && active[j - 1]->x > e->x; j--) {
        active[j] = active[j - 1];
        active[j - 1] = e;
      }
    }

    /* Spans by fill rule. */
    int nxs = 0;
    if (winding_p) {
      int w = 0;
      for (int i = 0; i < nactive; i++) {
        int was = w;
        w += active[i]->dir;
        if (!was && w)
          xs[nxs++] = active[i]->x;
        else if (was && !w)
          xs[nxs++] = active[i]->x;
      }
    } else {
      for (int i = 0; i < nactive; i++)
        xs[nxs++] = active[i]->x;
    }
    nxs &= ~1;

    /* Merge zero-width-separated spans so equal rows compare equal. */
    {
      int m = 0;
      for (int i = 0; i < nxs; i += 2) {
        if (xs[i] >= xs[i + 1]) continue;
        if (m && xs[m - 1] == xs[i]) {
          xs[m - 1] = xs[i + 1];
        } else {
          xs[m++] = xs[i];
          xs[m++] = xs[i + 1];
        }
      }
      nxs = m;
    }

    if (npxs == nxs && !memcmp (xs, pxs, nxs * sizeof(int))) {
      prows++;
    } else {
      if (npxs > 0)
        flush_rows (dpy, d, gc, &rects, &nrects, &rcap, pxs, npxs,
                    prow, prows, width);
      int *t = pxs; pxs = xs; xs = t;
      npxs = nxs;
      prow = y;
      prows = 1;
    }
  }
  if (npxs > 0)
    flush_rows (dpy, d, gc, &rects, &nrects, &rcap, pxs, npxs,
                prow, prows, width);

  if (nrects)
    JWXYZ_VTBL(dpy)->fill_rects (dpy, d, gc, rects, nrects, gcv->foreground);

 DONE:
  free (rects);
  free (pxs);
  free (xs);
  free (active);
  free (edges);
  free (px);
  return 0;
}

static int (*gl_put_image) (Display *, Drawable, GC, XImage *,
                            int, int, int, int, unsigned int, unsigned int);

static int
web_put_image (Display *dpy, Drawable d, GC gc, XImage *image,
               int src_x, int src_y, int dest_x, int dest_y,
               unsigned int w, unsigned int h)
{
  if (dest_x < 0) {
    /* 1bpp images can only start on a byte boundary in jwxyz-gl.c, so clip
       whole bytes and leave the rest (under 8 pixels) to it, as before. */
    int clip = -dest_x;
    if (w <= (unsigned) clip) return 0;
    if (image->bits_per_pixel == 1) clip &= ~7;
    src_x += clip;
    w -= clip;
    dest_x += clip;
  }
  if (dest_y < 0) {
    if (h <= (unsigned) -dest_y) return 0;
    src_y -= dest_y;
    h += dest_y;
    dest_y = 0;
  }
  return gl_put_image (dpy, d, gc, image, src_x, src_y, dest_x, dest_y, w, h);
}

/* Spans from miwideline.c: one per row, mostly in y order, so runs of
   equal spans on consecutive rows become one taller rectangle. */
void
jwxyz_mi_fill_spans (Display *dpy, Drawable d, GC gc, unsigned long pixel,
                     int n, const XPoint *pts, const int *widths)
{
  XRectangle stack[64], *rects = stack;
  if (n > 64 && !(rects = malloc (n * sizeof(*rects))))
    return;
  int nrects = 0;
  for (int i = 0; i < n; i++) {
    if (widths[i] <= 0) continue;
    XRectangle *r = nrects ? &rects[nrects - 1] : NULL;
    if (r && r->x == pts[i].x && r->width == widths[i] &&
        r->y + r->height == pts[i].y) {
      r->height++;
      continue;
    }
    r = &rects[nrects++];
    r->x = pts[i].x;
    r->y = pts[i].y;
    r->width = widths[i];
    r->height = 1;
  }
  if (nrects)
    JWXYZ_VTBL(dpy)->fill_rects (dpy, d, gc, rects, nrects, pixel);
  if (rects != stack)
    free (rects);
}

static void (*gl_fill_rects) (Display *, Drawable, GC, const XRectangle *,
                              unsigned long, unsigned long);

/* Fills queued since the last flush with a logic op, by bounding box. */
#define LOGIC_QUEUE 256
static struct {
  Drawable d;
  int function;
  int n;
  struct { int x0, y0, x1, y1; unsigned long pixel; } r[LOGIC_QUEUE];
} logic_queue;

/* Whether f(f(dst, src), src) == f(dst, src) for every bit.  GX function
   bit ((!src) << 1 | !dst) is the result for that src and dst bit. */
static Bool
function_idempotent (int f)
{
  for (int s = 0; s < 2; s++)
    for (int d = 0; d < 2; d++) {
      int r = (f >> (((1 - s) << 1) | (1 - d))) & 1;
      if (((f >> (((1 - s) << 1) | (1 - r))) & 1) != r)
        return False;
    }
  return True;
}

static void
web_fill_rects (Display *dpy, Drawable d, GC gc, const XRectangle *rects,
                unsigned long n, unsigned long pixel)
{
  int function = gc ? JWXYZ_VTBL(dpy)->gc_gcv (gc)->function : GXcopy;
  if (function == GXcopy || !n) {
    logic_queue.n = 0;
    gl_fill_rects (dpy, d, gc, rects, n, pixel);
    return;
  }

  int x0 = rects[0].x, y0 = rects[0].y;
  int x1 = x0 + rects[0].width, y1 = y0 + rects[0].height;
  for (unsigned long i = 1; i < n; i++) {
    const XRectangle *r = &rects[i];
    if (r->x < x0) x0 = r->x;
    if (r->y < y0) y0 = r->y;
    if (r->x + r->width > x1) x1 = r->x + r->width;
    if (r->y + r->height > y1) y1 = r->y + r->height;
  }

  Bool flush = (logic_queue.d != d || logic_queue.function != function ||
                logic_queue.n == LOGIC_QUEUE);
  Bool idem = function_idempotent (function);
  for (int i = 0; !flush && i < logic_queue.n; i++) {
    const typeof (logic_queue.r[0]) *q = &logic_queue.r[i];
    if (x0 < q->x1 && q->x0 < x1 && y0 < q->y1 && q->y0 < y1 &&
        !(idem && q->pixel == pixel))
      flush = True;
  }
  if (flush) {
    jwxyz_gl_flush (dpy);
    logic_queue.n = 0;
    logic_queue.d = d;
    logic_queue.function = function;
  }
  logic_queue.r[logic_queue.n].x0 = x0;
  logic_queue.r[logic_queue.n].y0 = y0;
  logic_queue.r[logic_queue.n].x1 = x1;
  logic_queue.r[logic_queue.n].y1 = y1;
  logic_queue.r[logic_queue.n++].pixel = pixel;
  gl_fill_rects (dpy, d, gc, rects, n, pixel);
}

static GC (*gl_create_gc) (Display *, Drawable, unsigned long, XGCValues *);

static GC
web_create_gc (Display *dpy, Drawable d, unsigned long mask, XGCValues *xgcv)
{
  GC gc = gl_create_gc (dpy, d, mask, xgcv);
  if (gc && !(mask & GCLineWidth))
    JWXYZ_VTBL(dpy)->gc_gcv (gc)->line_width = 0;
  return gc;
}

/* mi/miline.h: DEFAULTZEROLINEBIAS, OCTANT2 | OCTANT3 | OCTANT4 | OCTANT5,
   indexed by octant bits XDECREASING 4, YDECREASING 2, YMAJOR 1. */
#define ZERO_LINE_BIAS ((1 << 3) | (1 << 7) | (1 << 6) | (1 << 4))

typedef struct {
  XPoint *p;
  int n, size;
  int width, height;          /* drawable: points outside are dropped */
} point_buf;

static void
zero_line (point_buf *b, int x1, int y1, int x2, int y2, Bool draw_last)
{
  int len = x2 - x1, e1 = y2 - y1, smaj = 1, smin = 1, octant = 0;
  Bool ymajor = False;
  if (len < 0) { len = -len; smaj = -1; octant |= 4; }
  if (e1 < 0)  { e1 = -e1;   smin = -1; octant |= 2; }
  if (len < e1) {
    int t = len; len = e1; e1 = t;
    t = smaj; smaj = smin; smin = t;
    ymajor = True;
    octant |= 1;
  }
  int e = -len;
  e1 <<= 1;
  int e3 = e << 1;
  e -= (ZERO_LINE_BIAS >> octant) & 1;
  if (draw_last) len++;

  if (b->n + len > b->size) {
    int size = (b->n + len) * 2;
    XPoint *p = realloc (b->p, size * sizeof(*p));
    if (!p) return;
    b->p = p;
    b->size = size;
  }
  int x = x1, y = y1;
  while (len--) {
    if (x >= 0 && y >= 0 && x < b->width && y < b->height) {
      b->p[b->n].x = x;
      b->p[b->n++].y = y;
    }
    if (ymajor) y += smaj; else x += smaj;
    e += e1;
    if (e >= 0) {
      if (ymajor) x += smin; else y += smin;
      e += e3;
    }
  }
}

static void
zero_flush (Display *dpy, Drawable d, GC gc, point_buf *b)
{
  if (b->n)
    JWXYZ_VTBL(dpy)->DrawPoints (dpy, d, gc, b->p, b->n, CoordModeOrigin);
  free (b->p);
}

static void
zero_polyline (Display *dpy, Drawable d, GC gc, XPoint *points, int count,
               int mode)
{
  XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  const XRectangle *frame = jwxyz_frame (d);
  point_buf b = { NULL, 0, 0, frame->width, frame->height };
  Bool cap = gcv->cap_style != CapNotLast;
  if (count == 1) {            /* fb draws nothing for a lone point */
    free (b.p);
    return;
  }
  int x0 = points[0].x, y0 = points[0].y;
  int x1 = x0, y1 = y0;
  for (int i = 1; i < count; i++) {
    int x2 = points[i].x, y2 = points[i].y;
    if (mode == CoordModePrevious) { x2 += x1; y2 += y1; }
    Bool last = (i == count - 1);
    Bool draw_last = False;
    if (last && cap) {
      /* fbbits.h POLYLINE skips the last point of a closed polyline, but
         only when both ends are inside the drawable; otherwise fbSegment
         draws it. */
      Bool inside = (x1 >= 0 && y1 >= 0 && x1 < b.width && y1 < b.height &&
                     x2 >= 0 && y2 >= 0 && x2 < b.width && y2 < b.height);
      draw_last = !(inside && x2 == x0 && y2 == y0);
    }
    zero_line (&b, x1, y1, x2, y2, draw_last);
    x1 = x2;
    y1 = y2;
  }
  zero_flush (dpy, d, gc, &b);
}

static int
web_draw_lines (Display *dpy, Drawable d, GC gc, XPoint *points, int count,
                int mode)
{
  if (count < 1)
    return 0;
  if (JWXYZ_VTBL(dpy)->gc_gcv (gc)->line_width < 1)
    zero_polyline (dpy, d, gc, points, count, mode);
  else
    jwxyz_mi_wide_line (dpy, d, gc, points, count, mode);
  return 0;
}

static int
web_draw_segments (Display *dpy, Drawable d, GC gc, XSegment *segs, int count)
{
  XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  if (gcv->line_width < 1) {
    const XRectangle *frame = jwxyz_frame (d);
    point_buf b = { NULL, 0, 0, frame->width, frame->height };
    for (int i = 0; i < count; i++)
      zero_line (&b, segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2,
                 gcv->cap_style != CapNotLast);
    zero_flush (dpy, d, gc, &b);
    return 0;
  }
  /* As mi/mipolyseg.c: each segment is a two-point polyline. */
  for (int i = 0; i < count; i++) {
    XPoint p[2] = { { segs[i].x1, segs[i].y1 }, { segs[i].x2, segs[i].y2 } };
    jwxyz_mi_wide_line (dpy, d, gc, p, 2, CoordModeOrigin);
  }
  return 0;
}

void
jwxyz_web_patch_vtable (Display *dpy)
{
  /* The vtable is upstream's `const struct jwxyz_vtbl gl_vtbl`, shared by
     every display and compared by address in jwxyz-gl.c, so patch the
     entries in place (WebAssembly memory has no read-only pages). */
  struct jwxyz_vtbl *vtbl = JWXYZ_VTBL(dpy);
  vtbl->FillPolygon = web_fill_polygon;
  if (vtbl->PutImage != web_put_image) {
    gl_put_image = vtbl->PutImage;
    vtbl->PutImage = web_put_image;
  }
  vtbl->draw_arc = jwxyz_mi_arc;
  if (vtbl->fill_rects != web_fill_rects) {
    gl_fill_rects = vtbl->fill_rects;
    vtbl->fill_rects = web_fill_rects;
  }
  if (vtbl->CreateGC != web_create_gc) {
    gl_create_gc = vtbl->CreateGC;
    vtbl->CreateGC = web_create_gc;
  }
  vtbl->DrawLines = web_draw_lines;
  vtbl->DrawSegments = web_draw_segments;
}
