/* wasmscreensaver: browser host for jwxyz.
 *
 * This is the web counterpart of upstream jwxyz/jwxyz-android.c, and is
 * modelled closely on it:
 *
 *   - It is the platform companion to jwxyz-gl.c (Xlib hacks, drawn with
 *     WebGL through FBO-backed Pixmaps) and jwxyz-image.c (CPU Pixmaps
 *     for the Xlib calls that GL hacks make);
 *   - It is how C calls into JavaScript for things WebGL can't do
 *     (fonts, images, URLs): see library_xss.js;
 *   - It exports the entry points that the JS loader uses to run a hack:
 *     xss_start, xss_frame, xss_resize, xss_event, xss_stop.
 *
 * Portions adapted from jwxyz-android.c,
 * Copyright © 2016-2026 Jamie Zawinski <jwz@jwz.org>
 *
 * Permission to use, copy, modify, distribute, and sell this software and its
 * documentation for any purpose is hereby granted without fee, provided that
 * the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation.  No representations are made about the suitability of this
 * software for any purpose.  It is provided "as is" without express or
 * implied warranty.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <time.h>
#include <unistd.h>
#include <emscripten.h>

#include <GLES/gl.h>
#include <GLES/glext.h>

#include "screenhackI.h"
#include "jwxyzI.h"
#include "jwzglesI.h"
#include "jwxyz-web.h"
#include "textclient.h"
#include "grabclient.h"
#include "pow2.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"

/* WebGL (GLES 2) framebuffer entry points.  Declared here rather than by
   including GLES2/gl2.h, which clashes with the GLES 1 headers above. */
#define GL_FRAMEBUFFER         0x8D40
#define GL_COLOR_ATTACHMENT0   0x8CE0
void glGenFramebuffers (GLsizei n, GLuint *framebuffers);
void glDeleteFramebuffers (GLsizei n, const GLuint *framebuffers);
void glBindFramebuffer (GLenum target, GLuint framebuffer);
void glFramebufferTexture2D (GLenum target, GLenum attachment,
                             GLenum textarget, GLuint texture, GLint level);
#define GL_READ_FRAMEBUFFER    0x8CA8
#define GL_DRAW_FRAMEBUFFER    0x8CA9
void glBlitFramebuffer (GLint, GLint, GLint, GLint, GLint, GLint, GLint,
                        GLint, GLbitfield, GLenum);

#undef countof
#define countof(x) (sizeof(x)/sizeof(*(x)))

/* Implemented in library_xss.js */
extern int  xss_js_create_gl (int gl);
extern void gles1_opaque_alpha (void);   /* gles1-webgl2.c */
extern void xss_js_log (int error_p, const char *msg);
extern void xss_js_fatal (const char *msg);
extern int  xss_js_load_font (int traits, int mask, const char *name,
                              int name_type, float size,
                              int *ascent_ret, int *descent_ret);
extern char *xss_js_font_family (int id);
extern void xss_js_release_font (int id);
extern unsigned char *xss_js_render_text (int id, const char *utf8,
                                          int antialias_p, int render_p,
                                          int *metrics_ret);
extern char *xss_js_unicode_name (unsigned long uc);
extern unsigned char *xss_js_take_image (int screenshot_p, int w, int h,
                                         int *w_ret, int *h_ret,
                                         char **name_ret);

/* Provided by hack-entry.c, compiled once per hack. */
extern struct xscreensaver_function_table *xss_hack_table;
extern const char *xss_hack_progname;

const char *progname;
const char *progclass;
int mono_p = 0;

static struct running_hack RH;
static jmp_buf jmp_target;
static Bool jmp_armed = False;


/***************************************************************************
  Deterministic seeding

  ya_rand_init() adds its seed to the PRNG state rather than replacing it,
  and upstream setup code calls ya_rand_init(0), which mixes in the time.
  When the page asks for a fixed seed, the linker routes every call through
  this wrapper (-Wl,--wrap=ya_rand_init) so the state is seeded exactly
  once, with that seed.  Each module instance starts with fresh memory, so
  this gives the same sequence on every run.
 */

static unsigned int forced_seed = 0;
static Bool seeded_p = False;

extern void __real_ya_rand_init (unsigned int);

void
__wrap_ya_rand_init (unsigned int seed)
{
  if (! forced_seed) {
    __real_ya_rand_init (seed);
  } else if (! seeded_p) {
    __real_ya_rand_init (forced_seed);
    seeded_p = True;
  }
}

/* Test clock.

  For comparing frames against native builds (test/), time must not depend
  on how fast the machine is.  xss_test_clock(1) puts gettimeofday, time and
  usleep on a virtual clock that starts at XSS_TEST_EPOCH and advances only
  by the delay each frame asks for, or one 60 Hz frame if that is 0 (and by
  any usleep inside a frame), as test/native-hooks.c does on the native
  side.  The linker routes those calls here with -Wl,--wrap; with the test
  clock off they pass through.
 */

/* 1e6 seconds (Jan 12 1970): small enough that time in milliseconds,
   tv_sec * 1000, still fits in 32 bits.  wasm32 has a 32-bit long and
   x86_64 a 64-bit one, so hacks that keep milliseconds in a long
   (spotlight, zoom: currentTimeInMs) wrapped on one side only. */
#define XSS_TEST_EPOCH 1000000LL
#define XSS_TEST_MIN_FRAME_US 16667   /* one frame at 60 Hz */

static Bool test_clock_p = False;
static long long vclock_us = 0;

extern int __real_gettimeofday (struct timeval *, void *);
extern time_t __real_time (time_t *);
extern int __real_usleep (useconds_t);
extern void __real_screenhack_usleep (unsigned long);

int
__wrap_gettimeofday (struct timeval *tv, void *tz)
{
  if (! test_clock_p) return __real_gettimeofday (tv, tz);
  tv->tv_sec  = vclock_us / 1000000;
  tv->tv_usec = vclock_us % 1000000;
  return 0;
}

time_t
__wrap_time (time_t *t)
{
  time_t now;
  if (! test_clock_p) return __real_time (t);
  now = (time_t) (vclock_us / 1000000);
  if (t) *t = now;
  return now;
}

int
__wrap_usleep (useconds_t us)
{
  if (! test_clock_p) return __real_usleep (us);
  vclock_us += us;
  return 0;
}

void
__wrap_screenhack_usleep (unsigned long us)
{
  if (! test_clock_p) { __real_screenhack_usleep (us); return; }
  vclock_us += us;
}

EMSCRIPTEN_KEEPALIVE void
xss_test_clock (int on)
{
  test_clock_p = !!on;
  vclock_us = XSS_TEST_EPOCH * 1000000LL;
}

extern void check_gl_error (const char *type);
static void screenhack_do_fps (Display *, Window, fps_state *, void *);


/***************************************************************************
  Logging and errors
 */

void
jwxyz_logv (Bool error, const char *fmt, va_list args)
{
  char buf[1024];
  vsnprintf (buf, sizeof(buf), fmt, args);
  xss_js_log (error, buf);
}

/* Upstream code calls this on unrecoverable errors.  We report it to the
   page, mark the hack dead, and unwind to the entry point that was
   running, as jwxyz-android.c does. */
void
jwxyz_abort (const char *fmt, ...)
{
  char buf[1024];
  va_list args;
  if (!fmt || !*fmt) fmt = "abort";
  va_start (args, fmt);
  vsnprintf (buf, sizeof(buf), fmt, args);
  va_end (args);
  xss_js_fatal (buf);
  RH.dead_p = True;
  if (jmp_armed)
    longjmp (jmp_target, 1);
  abort();
}


/***************************************************************************
  Resources

  Lookup order (last one wins): upstream's built-in mobile defaults, the
  hack's own *defaults, then whatever the embedding page passed in.
 */

static void
res_set (struct running_hack *rh, const char *key, const char *val)
{
  for (int i = 0; i < rh->nres; i++)
    if (!strcmp (rh->res[i].key, key)) {
      free (rh->res[i].val);
      rh->res[i].val = strdup (val);
      return;
    }
  if (rh->nres >= rh->res_size) {
    rh->res_size = rh->res_size ? rh->res_size * 2 : 64;
    rh->res = realloc (rh->res, rh->res_size * sizeof(*rh->res));
  }
  rh->res[rh->nres].key = strdup (key);
  rh->res[rh->nres].val = strdup (val);
  rh->nres++;
}

static const char *
res_get (struct running_hack *rh, const char *key)
{
  for (int i = rh->nres - 1; i >= 0; i--)
    if (!strcmp (rh->res[i].key, key))
      return rh->res[i].val;
  return NULL;
}

/* Parse one "*name: value" line from a hack's defaults. */
static void
res_parse_default (struct running_hack *rh, const char *line0)
{
  char *line = strdup (line0);
  char *key = line, *val;
  while (*key == '.' || *key == '*' || *key == ' ' || *key == '\t')
    key++;
  val = key;
  while (*val && *val != ':')
    val++;
  if (*val == ':') {
    *val++ = 0;
    while (*val == ' ' || *val == '\t')
      val++;
    size_t L = strlen (val);
    while (L > 0 && (val[L-1] == ' ' || val[L-1] == '\t'))
      val[--L] = 0;
    /* Keep dotted names: hacks look some up as is, e.g. bsod asks for
       "macsbug.foreground" from ".macsbug.foreground: Black".  Lookups
       are by exact name, so wildcards inside a name can't match. */
    if (!strchr (key, '*'))
      res_set (rh, key, val);
  }
  free (line);
}

/* A setting from the page.  Accepts either a resource name ("speed") or a
   command-line option as listed in the hack's man page ("-speed",
   "-no-trails"), which is mapped through the hack's option table. */
static void
res_set_user (struct running_hack *rh, const char *key, const char *val)
{
  if (*key != '-') {
    res_set (rh, key, val);
    return;
  }

  /* "--foo" and "-foo" are the same, as with the native hacks. */
  if (key[1] == '-') key++;

  /* Options handled by the screenhack framework, not the hack. */
  if (!strcmp (key, "-fps")) {
    res_set (rh, "doFPS", "True");
    return;
  } else if (!strcmp (key, "-no-fps")) {
    res_set (rh, "doFPS", "False");
    return;
  }

  const XrmOptionDescRec *o = rh->xsft->options;
  for (; o && o->option; o++) {
    if (strcmp (o->option, key)) continue;
    const char *spec = o->specifier;
    while (*spec == '.' || *spec == '*') spec++;
    if (o->argKind == XrmoptionNoArg)
      res_set (rh, spec, (const char *) o->value);
    else
      res_set (rh, spec, val);
    return;
  }
  Log ("%s: unknown option \"%s\" ignored", progname, key);
}

static char *
get_string_resource_window (Window window, char *name)
{
  const char *v = res_get (window->window.rh, name);
  return v ? strdup (v) : NULL;
}

char *
get_string_resource (Display *dpy, char *name, char *class)
{
  return get_string_resource_window (RootWindow (dpy, 0), name);
}


/***************************************************************************
  Pixmaps and drawables
 */

static void
create_pixmap (Window win, Drawable p)
{
  Assert (p->frame.width,  "p->frame.width");
  Assert (p->frame.height, "p->frame.height");

  if (win->window.rh->jwxyz_gl_p) {
    glGenTextures (1, &p->texture);
    glBindTexture (GL_TEXTURE_2D, p->texture);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA,
                  to_pow2 (p->frame.width), to_pow2 (p->frame.height),
                  0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  } else {
    p->image_data = calloc (p->frame.width * p->frame.height, 4);
  }
}

static void
free_pixmap (struct running_hack *rh, Pixmap p)
{
  if (rh->jwxyz_gl_p) {
    glDeleteTextures (1, &p->texture);
    p->texture = 0;
  } else {
    free (p->image_data);
    p->image_data = NULL;
  }
}

static void
finish_bind_drawable (Display *dpy, Drawable dst)
{
  glViewport (0, 0, dst->frame.width, dst->frame.height);
  jwxyz_set_matrices (dpy, dst->frame.width, dst->frame.height, False);
}

static void
bind_drawable_fbo (struct running_hack *rh, Drawable d)
{
  glBindFramebuffer (GL_FRAMEBUFFER, d->texture ? rh->fb_pixmap : 0);
  if (d->texture)
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                            GL_TEXTURE_2D, d->texture, 0);
}

void
jwxyz_bind_drawable (Display *dpy, Window w, Drawable d)
{
  struct running_hack *rh = w->window.rh;
  if (rh->current_drawable != d) {
    bind_drawable_fbo (rh, d);
    finish_bind_drawable (dpy, d);
    rh->current_drawable = d;
  }
}

/* Scratch texture for copies within one drawable, and an FBO around it.
   Both are kept between calls; the texture only grows. */
static void
copy_scratch (struct running_hack *rh, Drawable src,
              unsigned width, unsigned height)
{
  if (!rh->copy_texture) {
    glGenTextures (1, &rh->copy_texture);
    glBindTexture (GL_TEXTURE_2D, rh->copy_texture);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers (1, &rh->copy_fbo);
  }
  if (width > rh->copy_texture_w || height > rh->copy_texture_h) {
    /* jwzgles wants powers of 2. */
    if (width > rh->copy_texture_w)  rh->copy_texture_w = to_pow2 (width);
    if (height > rh->copy_texture_h) rh->copy_texture_h = to_pow2 (height);
    glBindTexture (GL_TEXTURE_2D, rh->copy_texture);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA,
                  rh->copy_texture_w, rh->copy_texture_h, 0,
                  GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, rh->copy_fbo);
    glFramebufferTexture2D (GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                            GL_TEXTURE_2D, rh->copy_texture, 0);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, src->texture ? rh->fb_pixmap : 0);
  }
}

void
jwxyz_gl_copy_area (Display *dpy, Drawable src, Drawable dst, GC gc,
                    int src_x, int src_y,
                    unsigned int width, unsigned int height,
                    int dst_x, int dst_y)
{
  Window w = XRootWindow (dpy, 0);
  struct running_hack *rh = w->window.rh;

  jwxyz_gl_flush (dpy);

  if (src->texture && src != dst) {
    /* Fast path: draw the source texture as a textured quad. */
    bind_drawable_fbo (rh, dst);
    finish_bind_drawable (dpy, dst);
    rh->current_drawable = NULL;

    jwxyz_gl_set_gc (dpy, gc);
    glBindTexture (GL_TEXTURE_2D, src->texture);
    jwxyz_gl_draw_image (dpy, gc, GL_TEXTURE_2D,
                         to_pow2 (src->frame.width),
                         to_pow2 (src->frame.height),
                         src_x, src->frame.height - src_y - height,
                         jwxyz_drawable_depth (src), width, height,
                         dst_x, dst_y, False);
    return;
  }

  /* Same drawable (or the source is the default framebuffer): go through
     a scratch texture.  Upstream's jwxyz_gl_copy_area_read_tex_image and
     write_tex_image reallocate a texture twice per call and draw a quad;
     hacks like slip do thousands of small self-copies a frame, which then
     run at a few frames per second.  A plain copy (GXcopy, no clip mask, no
     alpha: what jwxyz_gl_set_gc leaves with blending off) is two
     glBlitFramebuffer calls instead, ten times faster. */
  int sy = src->frame.height - src_y - height;
  int dy = dst->frame.height - dst_y - height;
  jwxyz_gl_set_gc (dpy, gc);
  if (src == dst && src->texture &&
      (!gc || JWXYZ_VTBL(dpy)->gc_gcv (gc)->function == GXcopy) &&
      !glIsEnabled (GL_BLEND)) {
    if (rh->current_drawable != src)
      bind_drawable_fbo (rh, src);
    copy_scratch (rh, src, width, height);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, rh->copy_fbo);
    glBlitFramebuffer (src_x, sy, src_x + width, sy + height,
                       0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer (GL_READ_FRAMEBUFFER, rh->copy_fbo);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, rh->fb_pixmap);
    glBlitFramebuffer (0, 0, width, height,
                       dst_x, dy, dst_x + width, dy + height,
                       GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer (GL_FRAMEBUFFER, rh->fb_pixmap);
    if (rh->current_drawable != dst) {
      finish_bind_drawable (dpy, dst);
      rh->current_drawable = dst;
    }
    return;
  }

  if (rh->current_drawable != src)
    bind_drawable_fbo (rh, src);
  copy_scratch (rh, src, width, height);
  glBindTexture (GL_TEXTURE_2D, rh->copy_texture);
  glCopyTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, src_x, sy, width, height);

  if (src != dst)
    bind_drawable_fbo (rh, dst);
  if (src != dst || rh->current_drawable != dst)
    finish_bind_drawable (dpy, dst);
  rh->current_drawable = dst;

  jwxyz_gl_draw_image (dpy, gc, GL_TEXTURE_2D,
                       rh->copy_texture_w, rh->copy_texture_h,
                       0, 0, jwxyz_drawable_depth (src), width, height,
                       dst_x, dst_y, False);
  check_gl_error ("jwxyz_gl_copy_area");
}

void
jwxyz_assert_drawable (Window main_window, Drawable d)
{
  check_gl_error ("jwxyz_assert_drawable");
}

ptrdiff_t
jwxyz_image_pitch (Drawable d)
{
  return d->frame.width * 4;
}

void *
jwxyz_image_data (Drawable d)
{
  Assert (d->image_data, "no image storage (i.e. keep Xlib off the Window)");
  return d->image_data;
}

const XRectangle *
jwxyz_frame (Drawable d)
{
  return &d->frame;
}

unsigned int
jwxyz_drawable_depth (Drawable d)
{
  return (d->type == WINDOW
          ? visual_depth (NULL, NULL)
          : d->pixmap.depth);
}

void
jwxyz_get_pos (Window w, XPoint *xvpos, XPoint *xp)
{
  xvpos->x = 0;
  xvpos->y = 0;
  if (xp) {
    xp->x = w->window.last_mouse_x;
    xp->y = w->window.last_mouse_y;
  }
}

Pixmap
XCreatePixmap (Display *dpy, Drawable d,
               unsigned int width, unsigned int height, unsigned int depth)
{
  Window win = XRootWindow (dpy, 0);
  Pixmap p = calloc (1, sizeof(*p));
  p->type = PIXMAP;
  p->frame.width = width;
  p->frame.height = height;
  Assert (depth == 1 || depth == visual_depth (NULL, NULL),
          "XCreatePixmap: bad depth");
  p->pixmap.depth = depth;
  create_pixmap (win, p);
  return p;
}

int
XFreePixmap (Display *d, Pixmap p)
{
  struct running_hack *rh = XRootWindow (d, 0)->window.rh;
  if (rh->jwxyz_gl_p) {
    jwxyz_gl_flush (d);
    if (rh->current_drawable == p)
      rh->current_drawable = NULL;
  }
  free_pixmap (rh, p);
  free (p);
  return 0;
}

double
current_device_rotation (void)
{
  return 0;
}

Bool
ignore_rotation_p (Display *dpy)
{
  return False;
}

float
jwxyz_scale (Window main_window)
{
  /* The canvas is sized in device pixels by the loader, and hacks are
     written for ~1:1 X11 pixels, so no extra scaling. */
  return 1;
}

float
jwxyz_font_scale (Window main_window)
{
  return jwxyz_scale (main_window);
}


/***************************************************************************
  Fonts and text, via canvas 2D in library_xss.js
 */

const char *
jwxyz_default_font_family (int require)
{
  return (require & JWXYZ_STYLE_MONOSPACE) ? "monospace" : "sans-serif";
}

void *
jwxyz_load_native_font (Window window,
                        int traits_jwxyz, int mask_jwxyz,
                        const char *font_name_ptr, size_t font_name_length,
                        int font_name_type, float size,
                        char **family_name_ret,
                        int *ascent_ret, int *descent_ret)
{
  char *name = NULL;
  if (font_name_ptr) {
    name = malloc (font_name_length + 1);
    memcpy (name, font_name_ptr, font_name_length);
    name[font_name_length] = 0;
  }
  int id = xss_js_load_font (traits_jwxyz, mask_jwxyz, name ? name : "",
                             font_name_type, size, ascent_ret, descent_ret);
  free (name);
  if (id <= 0) return NULL;
  if (family_name_ret)
    *family_name_ret = xss_js_font_family (id);
  return (void *) (intptr_t) id;
}

void
jwxyz_release_native_font (Display *dpy, void *native_font)
{
  xss_js_release_font ((int) (intptr_t) native_font);
}

/* XDrawString into a 1-bit Pixmap (flag does this).  jwxyz_draw_string
   always XPutImages a 32-bit image of the text, which jwxyz-gl.c refuses
   with a 1-bit GC ("jwxyz_gl_draw_image: bad depths"); Android never runs
   a hack that does this.  Draw it with a 32-bit GC instead, in white for
   pixel 1 and black for pixel 0: that is how jwxyz-gl.c stores 1-bit
   drawables.  Linked with --wrap=jwxyz_draw_string, which catches the
   reference from jwxyz-gl.c's vtable. */
int __real_jwxyz_draw_string (Display *, Drawable, GC, int, int,
                              const char *, size_t, int);
int
__wrap_jwxyz_draw_string (Display *dpy, Drawable d, GC gc, int x, int y,
                          const char *str, size_t len, int utf8_p)
{
  if (JWXYZ_VTBL(dpy)->gc_depth (gc) != 1)
    return __real_jwxyz_draw_string (dpy, d, gc, x, y, str, len, utf8_p);

  const XGCValues *gcv = JWXYZ_VTBL(dpy)->gc_gcv (gc);
  XGCValues v;
  unsigned long mask = GCFunction | GCForeground | GCBackground | GCFont;
  memset (&v, 0, sizeof(v));
  v.function   = gcv->function;
  v.foreground = gcv->foreground ? WhitePixel (dpy, 0) : BlackPixel (dpy, 0);
  v.background = gcv->background ? WhitePixel (dpy, 0) : BlackPixel (dpy, 0);
  v.font       = gcv->font;
  if (gcv->clip_mask) {
    v.clip_mask = gcv->clip_mask;
    v.clip_x_origin = gcv->clip_x_origin;
    v.clip_y_origin = gcv->clip_y_origin;
    mask |= GCClipMask | GCClipXOrigin | GCClipYOrigin;
  }
  GC gc32 = XCreateGC (dpy, XRootWindow (dpy, 0), mask, &v);
  JWXYZ_VTBL(dpy)->gc_gcv (gc32)->antialias_p = gcv->antialias_p;
  int ret = __real_jwxyz_draw_string (dpy, d, gc32, x, y, str, len, utf8_p);
  XFreeGC (dpy, gc32);
  return ret;
}

void
jwxyz_render_text (Display *dpy, void *native_font,
                   const char *str, size_t len, Bool utf8, Bool antialias_p,
                   XCharStruct *cs, char **pixmap_ret)
{
  char *s2;
  if (utf8) {
    s2 = malloc (len + 1);
    memcpy (s2, str, len);
    s2[len] = 0;
  } else {	/* Latin1 to UTF8 */
    s2 = malloc (len * 2 + 1);
    unsigned char *s3 = (unsigned char *) s2;
    for (size_t i = 0; i < len; i++) {
      unsigned char c = ((unsigned char *) str)[i];
      if (! (c & 0x80)) {
        *s3++ = c;
      } else {
        *s3++ = (0xC0 | (0x03 & (c >> 6)));
        *s3++ = (0x80 | (0x3F & c));
      }
    }
    *s3 = 0;
  }

  int m[5] = { 0, };
  unsigned char *bits =
    xss_js_render_text ((int) (intptr_t) native_font, s2, antialias_p,
                        pixmap_ret != NULL, m);
  free (s2);

  cs->lbearing = m[0];
  cs->rbearing = m[1];
  cs->width    = m[2];
  cs->ascent   = m[3];
  cs->descent  = m[4];
  if (pixmap_ret)
    *pixmap_ret = (char *) bits;
  else if (bits)
    free (bits);
}

char *
jwxyz_unicode_character_name (Display *dpy, Font fid, unsigned long uc)
{
  char *ret = xss_js_unicode_name (uc);
  if (!ret) asprintf (&ret, "U+%.4lX", uc);
  return ret;
}


/***************************************************************************
  Images

  utils/grabclient.c calls this (synchronously, as on Android) when a hack
  wants a screenshot or a photo.  The page's image provider (see
  web/xscreensaver.js) keeps decoded images ready, so we can hand one over
  without waiting.  Returning NULL makes grabclient draw color bars, which
  is also what native xscreensaver does when it has no image.
 */

char *
jwxyz_draw_random_image (Display *dpy, Drawable drawable, GC gc,
                         XRectangle *geom)
{
  Bool images_p =
    get_boolean_resource (dpy, "chooseRandomImages", "ChooseRandomImages");
  Bool grab_p =
    get_boolean_resource (dpy, "grabDesktopImages", "GrabDesktopImages");

  if (!images_p && !grab_p)
    return NULL;

  if (grab_p && images_p) {
    grab_p = !(random() & 5);    /* if both, screenshot 1/5th of the time */
    images_p = !grab_p;
  }

  int w = 0, h = 0;
  char *name = NULL;
  unsigned char *px =
    xss_js_take_image (grab_p, drawable->frame.width, drawable->frame.height,
                       &w, &h, &name);
  if (!px) {
    /* Try the other kind before giving up. */
    if (get_boolean_resource (dpy, grab_p ? "chooseRandomImages"
                                          : "grabDesktopImages", ""))
      px = xss_js_take_image (!grab_p, drawable->frame.width,
                              drawable->frame.height, &w, &h, &name);
    if (!px) return NULL;
  }

  XImage *img = XCreateImage (dpy, NULL, visual_depth (NULL, NULL),
                              ZPixmap, 0, (char *) px, w, h, 0, w * 4);
  int x = ((int) drawable->frame.width  - w) / 2;
  int y = ((int) drawable->frame.height - h) / 2;
  XPutImage (dpy, drawable, gc, img, 0, 0, x, y, w, h);
  if (geom) {
    geom->x = x;
    geom->y = y;
    geom->width  = w;
    geom->height = h;
  }
  XDestroyImage (img);   /* frees px */
  return name ? name : strdup ("image");
}

/* Decodes images that hacks carry inside themselves (images/gen/*_png.h).
   Same result as the Android version: a 32-bit RGBA XImage. */
XImage *
jwxyz_png_to_ximage (Display *dpy, Visual *visual,
                     const unsigned char *png_data, unsigned long data_size)
{
  int w = 0, h = 0, n = 0;
  unsigned char *px = stbi_load_from_memory (png_data, (int) data_size,
                                             &w, &h, &n, 4);
  if (!px) {
    Log ("png decode failed: %s", stbi_failure_reason());
    return NULL;
  }

  XImage *img = XCreateImage (dpy, NULL, 32, ZPixmap, 0, NULL,
                              w, h, 8, w * 4);
  img->data = (char *) malloc (img->bytes_per_line * h);
  memcpy (img->data, px, img->bytes_per_line * h);
  stbi_image_free (px);

  /* WebAssembly is little-endian; bytes are R, G, B, A. */
  img->byte_order = img->bitmap_bit_order = LSBFirst;
  img->red_mask   = 0x000000FF;
  img->green_mask = 0x0000FF00;
  img->blue_mask  = 0x00FF0000;
  return img;
}

char **
android_list_asset_files (Window window, const char *dir)
{
  return NULL;
}

char *
android_read_asset_file (Window window, const char *dir, const char *file)
{
  return NULL;
}

char *
textclient_mobile_url_string (Display *dpy, const char *url)
{
  return strdup ("");
}


/***************************************************************************
  FPS
 */

static void
screenhack_do_fps (Display *dpy, Window w, fps_state *fpst, void *closure)
{
  fps_compute (fpst, 0, -1);
  fps_draw (fpst);
}


/***************************************************************************
  Entry points called from JavaScript
 */

static void
prepare_context (struct running_hack *rh)
{
  if (rh->jwxyz_gl_p)
    rh->current_drawable = NULL;
  if (rh->xsft->visual == GL_VISUAL)
    jwzgles_make_current (rh->gles_state);
}

/* Name of the hack compiled into this module. */
EMSCRIPTEN_KEEPALIVE const char *
xss_name (void)
{
  return xss_hack_progname;
}

/* The hack's built-in resource defaults, "key\tvalue\n" per line, so the
   page can show and validate settings.  Caller frees. */
EMSCRIPTEN_KEEPALIVE char *
xss_defaults (void)
{
  struct running_hack tmp;
  memset (&tmp, 0, sizeof(tmp));
  const char *const *defs = xss_hack_table->defaults;
  for (; defs && *defs; defs++)
    res_parse_default (&tmp, *defs);
  size_t L = 1;
  for (int i = 0; i < tmp.nres; i++)
    L += strlen (tmp.res[i].key) + strlen (tmp.res[i].val) + 2;
  char *out = malloc (L), *s = out;
  for (int i = 0; i < tmp.nres; i++) {
    s += sprintf (s, "%s\t%s\n", tmp.res[i].key, tmp.res[i].val);
    free (tmp.res[i].key);
    free (tmp.res[i].val);
  }
  *s = 0;
  free (tmp.res);
  return out;
}

static void
apply_settings (struct running_hack *rh, const char *settings)
{
  if (!settings) return;
  char *copy = strdup (settings), *line, *save = NULL;
  for (line = strtok_r (copy, "\n", &save); line;
       line = strtok_r (NULL, "\n", &save)) {
    char *tab = strchr (line, '\t');
    if (tab) {
      *tab = 0;
      res_set_user (rh, line, tab + 1);
    } else {
      res_set_user (rh, line, "");
    }
  }
  free (copy);
}

/* Sets up the hack on the module's canvas.

   base:     "key\tvalue\n" pairs that act as site-wide defaults: the
             hack's own defaults override them (e.g. grabDesktopImages).
   settings: "key\tvalue\n" pairs from the page's config for this hack;
             keys are resource names or command-line options.  These
             override everything.
   seed:     PRNG seed, or 0 for a random one.

   Returns 1 on success. */
EMSCRIPTEN_KEEPALIVE int
xss_start (int w, int h, const char *base, const char *settings,
           unsigned int seed)
{
  struct running_hack *rh = &RH;
  memset (rh, 0, sizeof(*rh));

  jmp_armed = True;
  if (setjmp (jmp_target)) { jmp_armed = False; return 0; }

  progname = xss_hack_progname;
  rh->xsft = xss_hack_table;
  progclass = rh->xsft->progclass;

  forced_seed = seed;
# undef ya_rand_init  /* This is the one and only place it is allowed */
  ya_rand_init (seed);

  Window wnd = (Window) calloc (1, sizeof(*wnd));
  wnd->window.rh = rh;
  wnd->frame.width = w;
  wnd->frame.height = h;
  wnd->type = WINDOW;
  rh->window = wnd;

  /* This has to come before resource processing.  It does not do
     graphics. */
  if (rh->xsft->setup_cb)
    rh->xsft->setup_cb (rh->xsft, rh->xsft->setup_arg);

  static const struct { const char *key, *val; } default_defaults[] = {
    { "doubleBuffer", "True" },
    { "multiSample",  "False" },
    { "texFontCacheSize", "30" },
    { "textMode", "date" },
    { "grabDesktopImages",  "False" },
    { "chooseRandomImages", "False" },
    { "doFPS", "False" },
  };
  for (int i = 0; i < countof(default_defaults); i++)
    res_set (rh, default_defaults[i].key, default_defaults[i].val);
  apply_settings (rh, base);

  for (const char *const *defs = rh->xsft->defaults; defs && *defs; defs++)
    res_parse_default (rh, *defs);

  apply_settings (rh, settings);

  /* Like Android: X11 hacks draw Xlib into GL textures; GL hacks get a
     CPU-side Xlib for the occasional XImage/Pixmap they use. */
  rh->jwxyz_gl_p = rh->xsft->visual == DEFAULT_VISUAL;

  rh->gl_ctx = xss_js_create_gl (!rh->jwxyz_gl_p);
  if (! rh->gl_ctx) {
    xss_js_fatal ("WebGL is not available");
    jmp_armed = False;
    return 0;
  }

  prepare_context (rh);

  if (rh->jwxyz_gl_p) {
    glGenFramebuffers (1, &rh->fb_pixmap);
    wnd->texture = 0;

    /* WebGL does not preserve the back buffer between frames, so render
       the window into a texture and blit it to the canvas each frame. */
    rh->frontbuffer_p = True;
    create_pixmap (wnd, wnd);
    rh->frontbuffer.type = PIXMAP;
    rh->frontbuffer.frame = wnd->frame;
    rh->frontbuffer.pixmap.depth = visual_depth (NULL, NULL);
    rh->frontbuffer.texture = 0;

    rh->dpy = jwxyz_gl_make_display (wnd);
  } else {
    create_pixmap (wnd, wnd);
    static const unsigned char rgba_bytes[] = {0, 1, 2, 3};
    rh->dpy = jwxyz_image_make_display (wnd, rgba_bytes);
  }

  Assert (wnd == XRootWindow (rh->dpy, 0), "Wrong root window.");
  if (rh->jwxyz_gl_p) {
    jwxyz_web_patch_vtable (rh->dpy);
    jwxyz_web_patch_vtable_mi (rh->dpy);
  }

  if (rh->jwxyz_gl_p)
    rh->copy_gc = XCreateGC (rh->dpy, &rh->frontbuffer, 0, NULL);

  if (rh->xsft->visual == GL_VISUAL)
    rh->gles_state = jwzgles_make_state ();

  jmp_armed = False;
  return 1;
}

/* Runs one frame.  Returns the hack's requested delay in microseconds
   before the next frame, or -1 if the hack has died. */
EMSCRIPTEN_KEEPALIVE double
xss_frame (void)
{
  struct running_hack *rh = &RH;
  unsigned long delay = 0;

  if (rh->dead_p || !rh->xsft) return -1;

  jmp_armed = True;
  if (setjmp (jmp_target)) { jmp_armed = False; return -1; }

  Window wnd = rh->window;
  prepare_context (rh);

  if (! rh->initted_p) {
    void *(*init_cb) (Display *, Window, void *) =
      (void *(*)(Display *, Window, void *)) rh->xsft->init_cb;

    if (rh->xsft->visual == DEFAULT_VISUAL) {
      unsigned int bg =
        get_pixel_resource (rh->dpy, 0, "background", "Background");
      XSetWindowBackground (rh->dpy, wnd, bg);
      XClearWindow (rh->dpy, wnd);
    }

    rh->closure = init_cb (rh->dpy, wnd, rh->xsft->setup_arg);
    rh->initted_p = True;

    /* On X11 the first events, PropertyNotify for the properties Xt sets
       on the new window, reach the hack's event handler after init and
       before the first draw.  xlockmore hacks with an event handler run
       their init_##() from there (xlockmore_event -> check_init), so their
       first frame comes one draw sooner than if init waited for the first
       draw; lisa and others that clear in init (MI_CLEARWINDOW defers the
       clear and skips that draw) were a frame behind.  Send one too. */
    if (rh->xsft->event_cb) {
      XEvent e;
      memset (&e, 0, sizeof(e));
      e.xany.type = 28;   /* PropertyNotify, which jwxyz.h doesn't name */
      rh->xsft->event_cb (rh->dpy, wnd, rh->closure, &e);
    }

    if (get_boolean_resource (rh->dpy, "doFPS", "DoFPS")) {
      rh->fpst = fps_init (rh->dpy, wnd);
      if (! rh->xsft->fps_cb) rh->xsft->fps_cb = screenhack_do_fps;
    } else {
      rh->fpst = NULL;
    }
  }

  delay = rh->xsft->draw_cb (rh->dpy, wnd, rh->closure);
  rh->frame_count++;
  /* A frame that asks for no delay still lasts until the next animation
     frame in the browser.  Hacks built for mobile (HAVE_MOBILE) return 0
     and pace themselves by the clock (xanalogtv, apple2, ...); without
     this their clock would never move. */
  if (test_clock_p) vclock_us += delay > 0 ? delay : XSS_TEST_MIN_FRAME_US;

  if (rh->jwxyz_gl_p)
    jwxyz_gl_flush (rh->dpy);

  if (rh->fpst && rh->xsft->fps_cb)
    rh->xsft->fps_cb (rh->dpy, wnd, rh->fpst, rh->closure);

  if (rh->jwxyz_gl_p && rh->frontbuffer_p)
    jwxyz_gl_copy_area (rh->dpy, wnd, &rh->frontbuffer, rh->copy_gc,
                        0, 0, wnd->frame.width, wnd->frame.height, 0, 0);

  if (! rh->jwxyz_gl_p)
    gles1_opaque_alpha ();   /* see xss_js_create_gl */

  jmp_armed = False;
  return (double) delay;
}

EMSCRIPTEN_KEEPALIVE void
xss_resize (int w, int h)
{
  struct running_hack *rh = &RH;
  if (rh->dead_p || !rh->xsft || w <= 0 || h <= 0) return;

  jmp_armed = True;
  if (setjmp (jmp_target)) { jmp_armed = False; return; }

  prepare_context (rh);
  glViewport (0, 0, w, h);

  Window wnd = rh->window;
  struct jwxyz_Drawable old = *wnd;
  wnd->frame.x = 0;
  wnd->frame.y = 0;
  wnd->frame.width  = w;
  wnd->frame.height = h;

  if (rh->jwxyz_gl_p) {
    if (rh->frontbuffer_p) {
      /* Keep what has been drawn so far, as an X server would: clear the
         new window to the background, then copy the old bits in. */
      create_pixmap (wnd, wnd);
      rh->frontbuffer.frame = wnd->frame;
      rh->current_drawable = NULL;
      jwxyz_window_resized (rh->dpy);
      if (rh->initted_p)
        XClearWindow (rh->dpy, wnd);
      jwxyz_gl_copy_area (rh->dpy, &old, wnd, rh->copy_gc, 0, 0,
                          MIN (old.frame.width,  wnd->frame.width),
                          MIN (old.frame.height, wnd->frame.height), 0, 0);
      jwxyz_gl_flush (rh->dpy);
      rh->current_drawable = NULL;
      glDeleteTextures (1, &old.texture);
    } else {
      jwxyz_window_resized (rh->dpy);
    }
  } else {
    free_pixmap (rh, wnd);
    create_pixmap (wnd, wnd);
    XClearWindow (rh->dpy, wnd);
  }

  if (rh->initted_p)
    rh->xsft->reshape_cb (rh->dpy, rh->window, rh->closure,
                          wnd->frame.width, wnd->frame.height);
  jmp_armed = False;
}

/* Delivers an input event.  type: 0 = button down, 1 = button up,
   2 = motion, 3 = key.  Returns whether the hack handled it. */
EMSCRIPTEN_KEEPALIVE int
xss_event (int type, int x, int y, int button_or_key)
{
  struct running_hack *rh = &RH;
  if (rh->dead_p || !rh->initted_p) return 0;

  XEvent e;
  memset (&e, 0, sizeof(e));
  switch (type) {
  case 0: case 1:
    e.xany.type = (type == 0 ? ButtonPress : ButtonRelease);
    e.xbutton.button = button_or_key ? button_or_key : Button1;
    e.xbutton.x = x;
    e.xbutton.y = y;
    break;
  case 2:
    e.xany.type = MotionNotify;
    e.xmotion.x = x;
    e.xmotion.y = y;
    break;
  case 3:
    e.xany.type = KeyPress;
    e.xkey.keycode = button_or_key;
    break;
  default:
    return 0;
  }

  if (type <= 2) {
    rh->window->window.last_mouse_x = x;
    rh->window->window.last_mouse_y = y;
  }

  if (! rh->xsft->event_cb) return 0;

  jmp_armed = True;
  if (setjmp (jmp_target)) { jmp_armed = False; return 0; }
  prepare_context (rh);
  int ret = rh->xsft->event_cb (rh->dpy, rh->window, rh->closure, &e);
  jmp_armed = False;
  return ret;
}

EMSCRIPTEN_KEEPALIVE void
xss_stop (void)
{
  struct running_hack *rh = &RH;
  if (!rh->xsft) return;

  jmp_armed = True;
  if (setjmp (jmp_target)) { jmp_armed = False; return; }

  if (rh->initted_p && !rh->dead_p) {
    prepare_context (rh);
    if (rh->fpst && rh->xsft->fps_free)
      rh->xsft->fps_free (rh->fpst);
    rh->xsft->free_cb (rh->dpy, rh->window, rh->closure);
  }
  rh->dead_p = True;
  jmp_armed = False;
}


/* init_GL(): the port links android/screenhack-android.c's, which always
   clears to black.  The X11 one (hacks/glx/xlock-gl-utils.c) clears to the
   hack's "background" resource: skulloop's is #666666, highvoltage's
   #FFFFCC.  Do that too.  (--wrap'ed in the Makefile; hacks call init_GL
   from their own objects.) */
void *__real_init_GL (void *mi);

void *
__wrap_init_GL (void *mi)
{
  void *ctx = __real_init_GL (mi);
  Display *dpy = RH.dpy;
  char *s = get_string_resource (dpy, "background", "Background");
  XColor c = { 0, };
  if (s && XParseColor (dpy, DefaultColormapOfScreen (DefaultScreenOfDisplay (dpy)), s, &c)) {
    glClearColor (c.red / 65535.0, c.green / 65535.0, c.blue / 65535.0, 1);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }
  free (s);
  return ctx;
}
