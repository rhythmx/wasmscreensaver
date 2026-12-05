/* The X server side of jwxyz-mi.c: runs the X server's own line and arc
   code (third_party/xserver-mi, from xorg-server 21.1.12, the version the
   native reference runs on Xvfb) and hands the resulting spans back
   through xss_mi_target.  Compiled against the stand-in headers in
   third_party/xserver-mi/shim, not against jwxyz.

   What Xvfb (fb + mi) does, and what this file does the same way:

     XDrawLines, width 0      fbPolyline / fbSegment: Bresenham with the
                              default zero-line bias (here: zero_line)
     XDrawSegments, width 0   fbPolySegment (here: zero_line per segment)
     XDrawLines, width >= 1   miWideLine (miWideDash for dashes)
     XDrawSegments, width>=1  miPolySegment: miWideLine per segment
     XDrawArcs                miPolyArc (miZeroPolyArc for width 0, as
                              fbPolyArc's fast path draws the same pixels)
     XFillArcs                miPolyFillArc
*/

#include "mi-shim.h"
#include "miline.h"
#include "xss-mi.h"

/* ---------------------------------------------------------------- GCs */

static void glue_fill_spans (DrawablePtr, GCPtr, int, DDXPointPtr, int *, int);
static void glue_poly_point (DrawablePtr, GCPtr, int, int, DDXPointPtr);
static void glue_poly_fill_rect (DrawablePtr, GCPtr, int, xRectangle *);
static void glue_push_pixels (GCPtr, PixmapPtr, DrawablePtr, int, int, int, int);

static const GCOps glue_ops = {
  glue_fill_spans, glue_poly_point, glue_poly_fill_rect, glue_push_pixels
};

static PixmapPtr glue_create_pixmap (ScreenPtr, int, int, int, unsigned);
static Bool glue_destroy_pixmap (PixmapPtr);

static ScreenRec glue_screen = {
  0, glue_create_pixmap, glue_destroy_pixmap
};

static void
init_gc (GCPtr gc)
{
  /* The protocol's defaults. */
  memset (gc, 0, sizeof(*gc));
  gc->pScreen = &glue_screen;
  gc->depth = 1;
  gc->alu = GXcopy;
  gc->planemask = ~0UL;
  gc->fgPixel = 0;
  gc->bgPixel = 1;
  gc->lineStyle = LineSolid;
  gc->capStyle = CapButt;
  gc->joinStyle = JoinMiter;
  gc->fillStyle = FillSolid;
  gc->arcMode = ArcPieSlice;
  gc->miTranslate = TRUE;
  gc->ops = &glue_ops;
}

GCPtr
GetScratchGC (unsigned depth, ScreenPtr screen)
{
  GCPtr gc = malloc (sizeof(*gc));
  if (gc) {
    init_gc (gc);
    gc->depth = depth;
  }
  return gc;
}

void
FreeScratchGC (GCPtr gc)
{
  free (gc);
}

int
ChangeGC (ClientPtr client, GCPtr gc, BITS32 mask, ChangeGCValPtr v)
{
  /* Values come in mask bit order. */
  if (mask & GCFunction)   gc->alu       = (v++)->val;
  if (mask & GCPlaneMask)  gc->planemask = (v++)->val;
  if (mask & GCForeground) gc->fgPixel   = (v++)->val;
  if (mask & GCBackground) gc->bgPixel   = (v++)->val;
  if (mask & GCLineWidth)  gc->lineWidth = (v++)->val;
  if (mask & GCLineStyle)  gc->lineStyle = (v++)->val;
  if (mask & GCCapStyle)   gc->capStyle  = (v++)->val;
  if (mask & GCJoinStyle)  gc->joinStyle = (v++)->val;
  if (mask & GCFillStyle)  gc->fillStyle = (v++)->val;
  return 0;
}

void
ValidateGC (DrawablePtr d, GCPtr gc)
{
}


/* ---------------------------------------------------------- drawables

   A DRAWABLE_WINDOW is the caller's target: spans go to its fill_spans.
   A DRAWABLE_PIXMAP is a scratch bitmap (one byte per pixel) that
   miWideArc draws into for non-idempotent GC functions and then pushes
   through the real GC with PushPixels, so every pixel is drawn once. */

static PixmapPtr
glue_create_pixmap (ScreenPtr screen, int w, int h, int depth, unsigned usage)
{
  PixmapPtr p = calloc (1, sizeof(*p));
  if (!p) return NULL;
  p->drawable.type = DRAWABLE_PIXMAP;
  p->drawable.depth = depth;
  p->drawable.bitsPerPixel = 8;
  p->drawable.width = w;
  p->drawable.height = h;
  p->drawable.pScreen = screen;
  p->drawable.priv = calloc ((size_t) w * h, 1);
  if (!p->drawable.priv) { free (p); return NULL; }
  return p;
}

static Bool
glue_destroy_pixmap (PixmapPtr p)
{
  if (p) {
    free (p->drawable.priv);
    free (p);
  }
  return TRUE;
}

static void
scratch_span (DrawablePtr d, int x, int y, int w, unsigned char v)
{
  if (y < 0 || y >= d->height) return;
  if (x < 0) { w += x; x = 0; }
  if (x + w > d->width) w = d->width - x;
  if (w > 0)
    memset ((unsigned char *) d->priv + (size_t) y * d->width + x, v, w);
}

void
miClearDrawable (DrawablePtr d, GCPtr gc)
{
  if (d->type == DRAWABLE_PIXMAP)
    memset (d->priv, gc->bgPixel & 1, (size_t) d->width * d->height);
}

static void
glue_fill_spans (DrawablePtr d, GCPtr gc, int n, DDXPointPtr pts,
                 int *widths, int sorted)
{
  if (n <= 0) return;
  if (d->type == DRAWABLE_PIXMAP) {
    /* Only ever drawn with GXcopy (see miWideArc). */
    for (int i = 0; i < n; i++)
      scratch_span (d, pts[i].x, pts[i].y, widths[i], gc->fgPixel & 1);
  } else {
    xss_mi_target *t = d->priv;
    t->fill_spans (t->closure, n, (const short *) pts, widths, gc->fgPixel);
  }
}

static void
glue_poly_point (DrawablePtr d, GCPtr gc, int mode, int npt, DDXPointPtr pts)
{
  if (npt <= 0) return;
  DDXPointPtr p = malloc (npt * sizeof(*p));
  int *w = malloc (npt * sizeof(*w));
  if (p && w) {
    int x = 0, y = 0;
    for (int i = 0; i < npt; i++) {
      if (mode == CoordModePrevious && i) { x += pts[i].x; y += pts[i].y; }
      else { x = pts[i].x; y = pts[i].y; }
      p[i].x = x; p[i].y = y; w[i] = 1;
    }
    glue_fill_spans (d, gc, npt, p, w, FALSE);
  }
  free (p);
  free (w);
}

static void
glue_poly_fill_rect (DrawablePtr d, GCPtr gc, int n, xRectangle *r)
{
  for (int i = 0; i < n; i++) {
    int h = r[i].height;
    if (h <= 0 || !r[i].width) continue;
    DDXPointPtr p = malloc (h * sizeof(*p));
    int *w = malloc (h * sizeof(*w));
    if (p && w) {
      for (int j = 0; j < h; j++) {
        p[j].x = r[i].x; p[j].y = r[i].y + j; w[j] = r[i].width;
      }
      glue_fill_spans (d, gc, h, p, w, TRUE);
    }
    free (p);
    free (w);
  }
}

static void
glue_push_pixels (GCPtr gc, PixmapPtr bitmap, DrawablePtr d,
                  int w, int h, int x, int y)
{
  const unsigned char *bits = bitmap->drawable.priv;
  int bw = bitmap->drawable.width;
  DDXPointPtr p = malloc ((w / 2 + 1) * sizeof(*p));
  int *widths = malloc ((w / 2 + 1) * sizeof(*widths));
  if (p && widths)
    for (int row = 0; row < h && row < bitmap->drawable.height; row++) {
      const unsigned char *b = bits + (size_t) row * bw;
      int n = 0;
      for (int col = 0; col < w && col < bw; ) {
        if (!b[col]) { col++; continue; }
        int start = col;
        while (col < w && col < bw && b[col]) col++;
        p[n].x = x + start; p[n].y = y + row; widths[n] = col - start;
        n++;
      }
      glue_fill_spans (d, gc, n, p, widths, TRUE);
    }
  free (p);
  free (widths);
}


/* ------------------------------------------------------ setting up */

static void
setup (xss_mi_target *t, DrawableRec *d, GC *gc)
{
  memset (d, 0, sizeof(*d));
  d->type = DRAWABLE_WINDOW;
  d->depth = 24;
  d->bitsPerPixel = 32;
  d->width = t->width;
  d->height = t->height;
  d->pScreen = &glue_screen;
  d->priv = t;

  init_gc (gc);
  gc->depth = 24;
  gc->alu = t->function;
  gc->fgPixel = t->fg;
  gc->bgPixel = t->bg;
  gc->lineWidth = t->line_width;
  gc->lineStyle = t->line_style;
  gc->capStyle = t->cap_style;
  gc->joinStyle = t->join_style;
  gc->arcMode = t->arc_mode;
}


/* ------------------------------------------------- zero-width lines

   fb's Bresenham (fbbits.h POLYLINE / POLYSEGMENT, fbseg.c fbSegment),
   clipped to the drawable with miZeroClipLine as fbSegment does.  Pixels
   go out as spans, one per run of pixels on a row. */

typedef struct {
  xss_mi_target *t;
  DDXPointRec *pts;
  int *widths;
  int n, cap;
} span_buf;

static void
buf_flush (span_buf *b, unsigned long pixel)
{
  if (b->n)
    b->t->fill_spans (b->t->closure, b->n, (const short *) b->pts,
                      b->widths, pixel);
  b->n = 0;
}

static void
buf_point (span_buf *b, int x, int y)
{
  if (b->n) {
    DDXPointRec *p = &b->pts[b->n - 1];
    int *w = &b->widths[b->n - 1];
    if (p->y == y) {
      if (x == p->x + *w) { ++*w; return; }
      if (x == p->x - 1) { p->x--; ++*w; return; }
    }
  }
  if (b->n == b->cap) {
    b->cap = b->cap ? b->cap * 2 : 256;
    b->pts = realloc (b->pts, b->cap * sizeof(*b->pts));
    b->widths = realloc (b->widths, b->cap * sizeof(*b->widths));
  }
  b->pts[b->n].x = x;
  b->pts[b->n].y = y;
  b->widths[b->n] = 1;
  b->n++;
}

static void
zero_line (span_buf *b, int x1, int y1, int x2, int y2, Bool draw_last)
{
  unsigned int bias = DEFAULTZEROLINEBIAS;
  int adx, ady, signdx, signdy, e, e1, e2, e3, len, axis, octant;
  int xmax = b->t->width - 1, ymax = b->t->height - 1;
  unsigned int oc1 = 0, oc2 = 0;

  CalcLineDeltas (x1, y1, x2, y2, adx, ady, signdx, signdy, 1, 1, octant);
  if (adx > ady) {
    axis = X_AXIS;
    e1 = ady << 1;
    e2 = e1 - (adx << 1);
    e = e1 - adx;
    len = adx;
  } else {
    axis = Y_AXIS;
    e1 = adx << 1;
    e2 = e1 - (ady << 1);
    e = e1 - ady;
    SetYMajorOctant (octant);
    len = ady;
  }
  FIXUP_ERROR (e, octant, bias);
  e3 = e2 - e1;
  e = e - e1;
  if (draw_last) len++;

  MIOUTCODES (oc1, x1, y1, 0, 0, xmax, ymax);
  MIOUTCODES (oc2, x2, y2, 0, 0, xmax, ymax);
  if (oc1 & oc2) return;
  if (oc1 | oc2) {
    int nx1 = x1, ny1 = y1, nx2 = x2, ny2 = y2, clip1 = 0, clip2 = 0;
    if (miZeroClipLine (0, 0, xmax, ymax, &nx1, &ny1, &nx2, &ny2,
                        adx, ady, &clip1, &clip2, octant, bias,
                        oc1, oc2) == -1)
      return;
    len = axis == X_AXIS ? abs (nx2 - nx1) : abs (ny2 - ny1);
    if (clip2 || draw_last) len++;
    if (clip1) {
      int cdx = abs (nx1 - x1), cdy = abs (ny1 - y1);
      if (axis == X_AXIS) e += e3 * cdy + e1 * cdx;
      else                e += e3 * cdx + e1 * cdy;
    }
    x1 = nx1;
    y1 = ny1;
  }

  /* fbBresSolid */
  while (len--) {
    buf_point (b, x1, y1);
    e += e1;
    if (axis == X_AXIS) {
      if (e >= 0) { y1 += signdy; e += e3; }
      x1 += signdx;
    } else {
      if (e >= 0) { x1 += signdx; e += e3; }
      y1 += signdy;
    }
  }
}


/* ------------------------------------------------------ entry points */

void
xss_mi_poly_line (xss_mi_target *t, int mode, int npt, const void *pts_in)
{
  const DDXPointRec *in = pts_in;
  if (npt <= 0) return;

  /* Absolute coordinates, as fbFixCoordModePrevious and miWideLine do. */
  DDXPointPtr pts = malloc (npt * sizeof(*pts));
  if (!pts) return;
  for (int i = 0; i < npt; i++) {
    pts[i] = in[i];
    if (mode == CoordModePrevious && i) {
      pts[i].x += pts[i - 1].x;
      pts[i].y += pts[i - 1].y;
    }
  }

  if (t->line_width == 0) {
    /* fbPolyline: segments with both ends inside the drawable are drawn
       without their last point, the final one gets it unless CapNotLast
       or it closes the figure; segments that need clipping go through
       fbSegment, which draws the final point regardless of closing. */
    span_buf b = { t };
    int xmax = t->width - 1, ymax = t->height - 1;
    if (npt == 1) {
      /* fbPolyline reads a second point that isn't there; X clients send
         at least two.  Draw the point, as a zero-length line would. */
      if (t->cap_style != CapNotLast)
        zero_line (&b, pts[0].x, pts[0].y, pts[0].x, pts[0].y, TRUE);
    }
    for (int i = 1; i < npt; i++) {
      Bool last = (i == npt - 1);
      Bool clipped =
        pts[i-1].x < 0 || pts[i-1].x > xmax || pts[i-1].y < 0 ||
        pts[i-1].y > ymax || pts[i].x < 0 || pts[i].x > xmax ||
        pts[i].y < 0 || pts[i].y > ymax;
      Bool draw_last = last && t->cap_style != CapNotLast;
      if (!clipped && draw_last &&
          pts[i].x == pts[0].x && pts[i].y == pts[0].y)
        draw_last = FALSE;
      zero_line (&b, pts[i-1].x, pts[i-1].y, pts[i].x, pts[i].y, draw_last);
    }
    buf_flush (&b, t->fg);
    free (b.pts);
    free (b.widths);
  } else {
    DrawableRec d;
    GC gc;
    setup (t, &d, &gc);
    if (gc.lineStyle == LineSolid)
      miWideLine (&d, &gc, CoordModeOrigin, npt, pts);
    else
      miWideDash (&d, &gc, CoordModeOrigin, npt, pts);
  }
  free (pts);
}

void
xss_mi_poly_segment (xss_mi_target *t, int nseg, const void *segs_in)
{
  const xSegment *segs = segs_in;
  if (nseg <= 0) return;
  if (t->line_width == 0) {
    span_buf b = { t };
    for (int i = 0; i < nseg; i++)
      zero_line (&b, segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2,
                 t->cap_style != CapNotLast);
    buf_flush (&b, t->fg);
    free (b.pts);
    free (b.widths);
  } else {
    /* miPolySegment */
    DrawableRec d;
    GC gc;
    setup (t, &d, &gc);
    for (int i = 0; i < nseg; i++) {
      DDXPointRec p[2] = { { segs[i].x1, segs[i].y1 },
                           { segs[i].x2, segs[i].y2 } };
      if (gc.lineStyle == LineSolid)
        miWideLine (&d, &gc, CoordModeOrigin, 2, p);
      else
        miWideDash (&d, &gc, CoordModeOrigin, 2, p);
    }
  }
}

void
xss_mi_poly_arc (xss_mi_target *t, int narcs, const void *arcs)
{
  if (narcs <= 0) return;
  DrawableRec d;
  GC gc;
  setup (t, &d, &gc);
  /* miWideArc offsets the arcs in place for non-idempotent functions. */
  xArc *copy = malloc (narcs * sizeof(xArc));
  if (!copy) return;
  memcpy (copy, arcs, narcs * sizeof(xArc));
  miPolyArc (&d, &gc, narcs, copy);
  free (copy);
}

void
xss_mi_poly_fill_arc (xss_mi_target *t, int narcs, const void *arcs)
{
  if (narcs <= 0) return;
  DrawableRec d;
  GC gc;
  setup (t, &d, &gc);
  xArc *copy = malloc (narcs * sizeof(xArc));
  if (!copy) return;
  memcpy (copy, arcs, narcs * sizeof(xArc));
  miPolyFillArc (&d, &gc, narcs, copy);
  free (copy);
}
