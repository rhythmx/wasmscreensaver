/* Plain-C interface between jwxyz-mi.c (Xlib side, jwxyz types) and
   mi-glue.c (X server side, the mi/ code in third_party/xserver-mi).  The
   two can't share a translation unit: both define GC, xArc, etc.

   Coordinates use the X protocol's layouts, which jwxyz's XPoint, XSegment
   and XArc share: points are {short x, y}, segments {short x1, y1, x2, y2},
   arcs {short x, y; unsigned short width, height; short angle1, angle2}. */

#ifndef XSS_MI_H
#define XSS_MI_H

typedef struct xss_mi_target {
  /* The drawable: mi clips zero-width lines to it. */
  int width, height;

  /* GC state, with X's values for the constants. */
  int function;                 /* GXcopy, GXxor, ... */
  int line_width, line_style, cap_style, join_style, arc_mode;
  unsigned long fg, bg;

  /* Receives the pixels to draw: n spans, span i covering
     [xy[2i], xy[2i] + widths[i]) on row xy[2i+1], in the given pixel.
     Each pixel is sent at most once per drawing call, so non-idempotent
     functions (GXxor) come out as in X. */
  void (*fill_spans) (void *closure, int n, const short *xy,
                      const int *widths, unsigned long pixel);
  void *closure;
} xss_mi_target;

void xss_mi_poly_line (xss_mi_target *t, int mode, int npt, const void *pts);
void xss_mi_poly_segment (xss_mi_target *t, int nseg, const void *segs);
void xss_mi_poly_arc (xss_mi_target *t, int narcs, const void *arcs);
void xss_mi_poly_fill_arc (xss_mi_target *t, int narcs, const void *arcs);

#endif /* XSS_MI_H */
