/* wasmscreensaver: browser host for jwxyz.
 *
 * Web counterpart of upstream jwxyz/jwxyz-android.h.  One running hack per
 * WebAssembly module instance, so the state lives in a single global.
 */

#ifndef WASMSS_JWXYZ_WEB_H
#define WASMSS_JWXYZ_WEB_H

#include "jwxyz.h"
#include "fps.h"

#define DEFAULT_VISUAL	-1
#define GL_VISUAL	-6

struct jwxyz_Drawable {
  enum { WINDOW, PIXMAP } type;
  XRectangle frame;

  /* JWXYZ_GL: backing texture, rendered to through an FBO.
     0 means the canvas's default framebuffer. */
  unsigned int texture;

  /* JWXYZ_IMAGE: CPU-side pixels (used for Xlib calls made by GL hacks). */
  void *image_data;

  union {
    struct {
      struct running_hack *rh;
      int last_mouse_x, last_mouse_y;
    } window;
    struct {
      int depth;
    } pixmap;
  };
};

struct resource_entry {
  char *key;
  char *val;
};

struct running_hack {
  struct xscreensaver_function_table *xsft;
  Display *dpy;
  Window window;
  fps_state *fpst;
  void *closure;

  Bool jwxyz_gl_p;           /* Xlib drawing goes through jwxyz-gl.c */
  int gl_ctx;                /* EMSCRIPTEN_WEBGL_CONTEXT_HANDLE */

  struct jwxyz_Drawable frontbuffer;
  GC copy_gc;
  Bool frontbuffer_p;
  unsigned int fb_pixmap;    /* FBO used to render into Pixmap textures */
  unsigned int copy_texture; /* scratch for XCopyArea within one drawable */
  unsigned int copy_fbo;     /* FBO around copy_texture */
  int copy_texture_w, copy_texture_h;
  Drawable current_drawable;

  jwzgles_state *gles_state;

  /* Resource database: later entries win.  Filled from upstream's
     default_defaults, then the hack's own defaults, then the embedding
     page's config. */
  struct resource_entry *res;
  int nres, res_size;

  unsigned long frame_count;
  Bool initted_p;
  Bool dead_p;
};

/* src/jwxyz-gl-fixes.c: XFillPolygon for Nonconvex and Complex shapes,
   XPutImage clipping. */
void jwxyz_web_patch_vtable (Display *dpy);

/* X11 wide lines (miwideline.c) and arcs (miarc.c), drawn as spans
   (jwxyz-gl-fixes.c). */
void jwxyz_mi_wide_line (Display *, Drawable, GC, const XPoint *,
                         int npoints, int mode);
int jwxyz_mi_arc (Display *, Drawable, GC, int x, int y,
                  unsigned int width, unsigned int height,
                  int angle1, int angle2, Bool fill_p);
void jwxyz_mi_fill_spans (Display *, Drawable, GC, unsigned long pixel,
                          int n, const XPoint *pts, const int *widths);

#endif /* WASMSS_JWXYZ_WEB_H */
