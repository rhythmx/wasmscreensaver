/* The .c/.h files in the directory above are copied unmodified from
   xorg-server 21.1.12 (mi/), the X server the native reference runs on
   (Ubuntu's xvfb 2:21.1.12); each keeps its MIT/X11 license notice.

   Stand-ins for the X server headers that the mi/ files next to this
   directory include (dix-config.h, gcstruct.h, regionstr.h, ...).  Every
   one of those names is a one-line header here that includes this file.

   Only what miwideline.c, miarc.c, mifillarc.c, mizerarc.c, mizerline.c,
   mizerclip.c and midash.c use is defined: drawables and GCs are reduced
   to the fields they read, and drawing goes through GCOps (FillSpans,
   PolyPoint, PolyFillRect, PushPixels) that mi-glue.c implements.  The
   types and constants have the X server's / X protocol's values.  */

#ifndef XSS_MI_SHIM_H
#define XSS_MI_SHIM_H

#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>
#include <math.h>

/* dix-config.h: as configured for Xvfb on Linux. */
#define HAVE_CBRT 1

#define _X_EXPORT
#define _X_INLINE inline
#define _X_UNUSED __attribute__((unused))
#define _X_COLD

typedef int Bool;
#ifndef TRUE
# define TRUE 1
# define FALSE 0
#endif

typedef uint32_t CARD32;
typedef uint16_t CARD16;
typedef uint8_t  CARD8;
typedef int32_t  INT32;
typedef int16_t  INT16;
typedef uint32_t BITS32;
typedef uint32_t XID;
typedef void    *pointer;

#define MAXSHORT SHRT_MAX
#define MINSHORT SHRT_MIN
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))

/* X protocol constants (X11/X.h) */
#define LineSolid       0
#define LineOnOffDash   1
#define LineDoubleDash  2
#define CapNotLast      0
#define CapButt         1
#define CapRound        2
#define CapProjecting   3
#define JoinMiter       0
#define JoinRound       1
#define JoinBevel       2
#define FillSolid       0
#define FillTiled       1
#define FillStippled    2
#define FillOpaqueStippled 3
#define ArcChord        0
#define ArcPieSlice     1
#define CoordModeOrigin   0
#define CoordModePrevious 1
#define Complex         0
#define Nonconvex       1
#define Convex          2
#define GXclear         0x0
#define GXand           0x1
#define GXandReverse    0x2
#define GXcopy          0x3
#define GXandInverted   0x4
#define GXnoop          0x5
#define GXxor           0x6
#define GXor            0x7
#define GXnor           0x8
#define GXequiv         0x9
#define GXinvert        0xa
#define GXorReverse     0xb
#define GXcopyInverted  0xc
#define GXorInverted    0xd
#define GXnand          0xe
#define GXset           0xf
#define GCFunction      (1L<<0)
#define GCPlaneMask     (1L<<1)
#define GCForeground    (1L<<2)
#define GCBackground    (1L<<3)
#define GCLineWidth     (1L<<4)
#define GCLineStyle     (1L<<5)
#define GCCapStyle      (1L<<6)
#define GCJoinStyle     (1L<<7)
#define GCFillStyle     (1L<<8)

/* X11/Xprotostr.h */
typedef struct _xPoint { INT16 x, y; } xPoint;
typedef struct _xSegment { INT16 x1, y1, x2, y2; } xSegment;
typedef struct _xRectangle { INT16 x, y; CARD16 width, height; } xRectangle;
typedef struct _xArc {
  INT16 x, y;
  CARD16 width, height;
  INT16 angle1, angle2;
} xArc;

typedef struct _DDXPoint { INT16 x, y; } DDXPointRec, *DDXPointPtr;
typedef struct _Box { short x1, y1, x2, y2; } BoxRec, *BoxPtr;

typedef struct _Screen *ScreenPtr;
typedef struct _GC *GCPtr;
typedef struct _Pixmap *PixmapPtr;
typedef void *ClientPtr;
#define NullClient ((ClientPtr) 0)

#define DRAWABLE_WINDOW 0
#define DRAWABLE_PIXMAP 1

typedef struct _Drawable {
  unsigned char type;
  unsigned char depth;
  unsigned char bitsPerPixel;
  short x, y;                 /* always 0 here: no windows inside windows */
  unsigned short width, height;
  ScreenPtr pScreen;
  unsigned long serialNumber;
  void *priv;                 /* mi-glue.c's target, or a scratch bitmap */
} DrawableRec, *DrawablePtr;

typedef struct _Pixmap {
  DrawableRec drawable;
} PixmapRec;

typedef struct _GCOps {
  void (*FillSpans) (DrawablePtr, GCPtr, int, DDXPointPtr, int *, int);
  void (*PolyPoint) (DrawablePtr, GCPtr, int, int, DDXPointPtr);
  void (*PolyFillRect) (DrawablePtr, GCPtr, int, xRectangle *);
  void (*PushPixels) (GCPtr, PixmapPtr, DrawablePtr, int, int, int, int);
} GCOps;

typedef struct _GC {
  ScreenPtr pScreen;
  unsigned char depth;
  unsigned int alu;
  unsigned long planemask;
  unsigned long fgPixel, bgPixel;
  unsigned int lineWidth;
  unsigned int lineStyle, capStyle, joinStyle, fillStyle, arcMode;
  unsigned char *dash;
  unsigned int numInDashList;
  int dashOffset;
  Bool miTranslate;
  unsigned long serialNumber;
  const GCOps *ops;
} GC;

typedef int DevPrivateKeyRec;

typedef struct _Screen {
  int devPrivates;
  PixmapPtr (*CreatePixmap) (ScreenPtr, int, int, int, unsigned);
  Bool (*DestroyPixmap) (PixmapPtr);
} ScreenRec;

#define CREATE_PIXMAP_USAGE_SCRATCH 1

typedef union { CARD32 val; pointer ptr; } ChangeGCVal, *ChangeGCValPtr;

int ChangeGC (ClientPtr, GCPtr, BITS32, ChangeGCValPtr);
void ValidateGC (DrawablePtr, GCPtr);
GCPtr GetScratchGC (unsigned depth, ScreenPtr);
void FreeScratchGC (GCPtr);

/* Xvfb never changes the zero-width line bias from the default
   (miline.h: DEFAULTZEROLINEBIAS, expanded where miGetZeroLineBias is). */
#define dixLookupPrivate(pp, key) ((void *) (unsigned long) DEFAULTZEROLINEBIAS)

static inline void *
xss_mi_reallocarray (void *p, size_t n, size_t size)
{
  if (size && n > SIZE_MAX / size) return NULL;
  return realloc (p, n * size);
}
#define reallocarray(p, n, s) xss_mi_reallocarray ((p), (n), (s))
#define xallocarray(n, s) xss_mi_reallocarray (NULL, (n), (s))
#define xalloc(n) malloc (n)

/* mi.h: the entry points of the files here. */
void miPolyArc (DrawablePtr, GCPtr, int, xArc *);
void miPolyFillArc (DrawablePtr, GCPtr, int, xArc *);
void miZeroPolyArc (DrawablePtr, GCPtr, int, xArc *);
void miWideArc (DrawablePtr, GCPtr, int, xArc *);
void miWideLine (DrawablePtr, GCPtr, int, int, DDXPointPtr);
void miWideDash (DrawablePtr, GCPtr, int, int, DDXPointPtr);
void miZeroLine (DrawablePtr, GCPtr, int, int, DDXPointRec *);
void miZeroDashLine (DrawablePtr, GCPtr, int, int, DDXPointRec *);
void miStepDash (int, int *, unsigned char *, int, int *);
void miClearDrawable (DrawablePtr, GCPtr);

#endif /* XSS_MI_SHIM_H */
