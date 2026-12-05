/* Just enough of the X server's DIX types for the mi code it shares with
 * us (miwideline.c, miarc.c), which is used close to verbatim: the
 * server's drawable and GC become the small structs below, and its
 * FillSpans, PolyFillRect and PolyPoint ops become jwxyz fill_rects calls
 * (through jwxyz_mi_fill_spans() in jwxyz-gl-fixes.c), so GC function,
 * clip mask and colour handling are shared with all other Xlib drawing.
 */

#ifndef WASMSS_MI_SHIM_H
#define WASMSS_MI_SHIM_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "jwxyzI.h"
#include "jwzglesI.h"
#include "jwxyz-web.h"

static void *
xallocarray (size_t n, size_t size)
{
  return (size && n > SIZE_MAX / size) ? NULL : malloc (n * size);
}

static void *
mi_reallocarray (void *p, size_t n, size_t size)
{
  return (size && n > SIZE_MAX / size) ? NULL : realloc (p, n * size);
}

#define reallocarray mi_reallocarray
#define XNFreallocarray mi_reallocarray

/* X.h constants jwxyz.h leaves out. */
#ifndef ArcChord
# define ArcChord 0
# define ArcPieSlice 1
#endif
#ifndef GXcopyInverted
# define GXcopyInverted 0xc
#endif
#ifndef FillTiled
# define FillTiled 1
# define FillStippled 2
# define FillOpaqueStippled 3
#endif

typedef unsigned long XID;
typedef uint32_t CARD32;
typedef uint16_t CARD16;

#define MAXSHORT 32767
#define MINSHORT (-MAXSHORT - 1)
#ifndef TRUE
# define TRUE 1
# define FALSE 0
#endif
#ifndef min
# define min(a, b) (((a) < (b)) ? (a) : (b))
# define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

/* X protocol coordinates are 16 bits; these have the layout of XPoint,
   XRectangle and XArc. */
typedef struct { short x, y; } DDXPointRec, *DDXPointPtr;
typedef struct { short x, y; unsigned short width, height; } xRectangle;
typedef struct {
  short x, y;
  unsigned short width, height;
  short angle1, angle2;
} xArc;

typedef struct mi_drawable {
  int x, y;                     /* unused: miTranslate is 0 */
} *DrawablePtr;

struct mi_gc;
struct mi_gc_ops {
  void (*FillSpans) (DrawablePtr, struct mi_gc *, int n, DDXPointPtr,
                     int *widths, int sorted);
  void (*PolyFillRect) (DrawablePtr, struct mi_gc *, int n, xRectangle *);
  void (*PolyPoint) (DrawablePtr, struct mi_gc *, int mode, int n,
                     DDXPointPtr);
};

typedef struct mi_gc {
  int lineWidth, lineStyle, capStyle, joinStyle, fillStyle, alu, arcMode;
  int miTranslate;
  unsigned long fgPixel, bgPixel;
  unsigned char *dash;          /* unused: LineSolid only */
  int dashOffset, numInDashList;
  struct mi_span_acc *acc;      /* for mi_acc_ops */
  const struct mi_gc_ops *ops;
  /* Where the spans go. */
  Display *dpy;
  Drawable d;
  GC gc;
} *GCPtr;

typedef union { unsigned long val; } ChangeGCVal;
#define NullClient 0
#define ChangeGC(client, pGC, mask, v) ((pGC)->fgPixel = (v)->val)
#define ValidateGC(pDraw, pGC) ((void) 0)

/* mi/mifpoly.h */
static int
ICEIL (double x)
{
  int _cTmp = x;
  return ((x == _cTmp) || (x < 0.0)) ? _cTmp : _cTmp + 1;
}

static void
mi_fill_spans (DrawablePtr pDraw, GCPtr pGC, int n, DDXPointPtr pts,
               int *widths, int sorted)
{
  /* DDXPointRec and XPoint are both {short x, y}. */
  jwxyz_mi_fill_spans (pGC->dpy, pGC->d, pGC->gc, pGC->fgPixel, n,
                       (const XPoint *) pts, widths);
}

static void
mi_poly_fill_rect (DrawablePtr pDraw, GCPtr pGC, int n, xRectangle *r)
{
  /* xRectangle has the layout of XRectangle. */
  JWXYZ_VTBL(pGC->dpy)->fill_rects (pGC->dpy, pGC->d, pGC->gc,
                                    (const XRectangle *) r, n, pGC->fgPixel);
}

static int
mi_cmp_point (const void *a, const void *b)
{
  const DDXPointRec *p = a, *q = b;
  return p->y != q->y ? p->y - q->y : p->x - q->x;
}

/* Points (zero-width arcs, one-pixel joins): sorted and merged into runs,
   so a circle is a few dozen rectangles rather than hundreds. */
static void
mi_poly_point (DrawablePtr pDraw, GCPtr pGC, int mode, int n, DDXPointPtr p)
{
  DDXPointPtr s = xallocarray (n, sizeof(*s));
  int *w = xallocarray (n, sizeof(*w));
  if (s && w) {
    int m = 0;
    memcpy (s, p, n * sizeof(*s));
    qsort (s, n, sizeof(*s), mi_cmp_point);
    for (int i = 0; i < n; i++) {
      if (m && s[m - 1].y == s[i].y && s[m - 1].x + w[m - 1] >= s[i].x) {
        if (s[i].x + 1 > s[m - 1].x + w[m - 1])
          w[m - 1] = s[i].x + 1 - s[m - 1].x;
      } else {
        s[m] = s[i];
        w[m++] = 1;
      }
    }
    mi_fill_spans (pDraw, pGC, m, s, w, TRUE);
  }
  free (s);
  free (w);
}

static const struct mi_gc_ops mi_ops = {
  mi_fill_spans, mi_poly_fill_rect, mi_poly_point
};

/* Span accumulator: stands in for the 1-bit scratch pixmap that mi draws
   into for rops that must touch each pixel once (GXxor, ...).  Spans
   collect here and mi_acc_flush() fills their union. */
struct mi_span_acc {
  DDXPointRec *pts;
  int *widths;
  int n, size;
};

static void
mi_acc_fill_spans (DrawablePtr pDraw, GCPtr pGC, int n, DDXPointPtr pts,
                   int *widths, int sorted)
{
  struct mi_span_acc *acc = pGC->acc;
  if (acc->n + n > acc->size) {
    int size = (acc->n + n) * 2;
    DDXPointRec *p = mi_reallocarray (acc->pts, size, sizeof(*p));
    if (p) acc->pts = p;
    int *w = mi_reallocarray (acc->widths, size, sizeof(*w));
    if (w) acc->widths = w;
    if (!p || !w) return;
    acc->size = size;
  }
  for (int i = 0; i < n; i++) {
    if (widths[i] <= 0) continue;
    acc->pts[acc->n] = pts[i];
    acc->widths[acc->n++] = widths[i];
  }
}

static void
mi_acc_poly_fill_rect (DrawablePtr pDraw, GCPtr pGC, int n, xRectangle *r)
{
  for (int i = 0; i < n; i++)
    for (int y = 0; y < r[i].height; y++) {
      DDXPointRec p = { r[i].x, r[i].y + y };
      int w = r[i].width;
      mi_acc_fill_spans (pDraw, pGC, 1, &p, &w, TRUE);
    }
}

static void
mi_acc_poly_point (DrawablePtr pDraw, GCPtr pGC, int mode, int n,
                   DDXPointPtr p)
{
  for (int i = 0; i < n; i++) {
    int w = 1;
    mi_acc_fill_spans (pDraw, pGC, 1, &p[i], &w, TRUE);
  }
}

static const struct mi_gc_ops mi_acc_ops = {
  mi_acc_fill_spans, mi_acc_poly_fill_rect, mi_acc_poly_point
};

static int
mi_cmp_span (const void *a, const void *b)
{
  const DDXPointRec *p = a, *q = b;
  return p->y != q->y ? p->y - q->y : p->x - q->x;
}

static void
mi_acc_flush (DrawablePtr pDraw, GCPtr pGC, struct mi_span_acc *acc)
{
  if (!acc->n) return;
  /* Sort (point, width) pairs by y, then x: pack them together first. */
  struct { DDXPointRec p; int w; } *t = xallocarray (acc->n, sizeof(*t));
  if (!t) { acc->n = 0; return; }
  for (int i = 0; i < acc->n; i++) {
    t[i].p = acc->pts[i];
    t[i].w = acc->widths[i];
  }
  qsort (t, acc->n, sizeof(*t), mi_cmp_span);
  int m = 0;
  for (int i = 0; i < acc->n; i++) {
    if (m && acc->pts[m - 1].y == t[i].p.y &&
        acc->pts[m - 1].x + acc->widths[m - 1] >= t[i].p.x) {
      int end = t[i].p.x + t[i].w;
      if (end > acc->pts[m - 1].x + acc->widths[m - 1])
        acc->widths[m - 1] = end - acc->pts[m - 1].x;
    } else {
      acc->pts[m] = t[i].p;
      acc->widths[m++] = t[i].w;
    }
  }
  free (t);
  mi_fill_spans (pDraw, pGC, m, acc->pts, acc->widths, TRUE);
  acc->n = 0;
}

static void
mi_acc_free (struct mi_span_acc *acc)
{
  free (acc->pts);
  free (acc->widths);
}

static void
mi_gc_init (struct mi_gc *mgc, Display *dpy, Drawable d, GC gc)
{
  XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  memset (mgc, 0, sizeof(*mgc));
  mgc->lineWidth = gcv->line_width;
  mgc->lineStyle = LineSolid;           /* jwxyz has no dashes */
  mgc->capStyle  = gcv->cap_style;
  mgc->joinStyle = gcv->join_style;
  mgc->fillStyle = FillSolid;           /* nor fill styles */
  mgc->arcMode   = ArcPieSlice;         /* nor arc modes */
  mgc->alu       = gcv->function;
  mgc->fgPixel   = gcv->foreground;
  mgc->bgPixel   = gcv->background;
  mgc->ops = &mi_ops;
  mgc->dpy = dpy;
  mgc->d = d;
  mgc->gc = gc;
}

#endif /* WASMSS_MI_SHIM_H */
