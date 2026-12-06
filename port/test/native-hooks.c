/* Deterministic hooks for native (X11) builds of the hacks, used as a test
   oracle for the WebAssembly port.

   The stock upstream objects are linked unchanged; GNU ld's --wrap routes
   a handful of calls through this file:

     ya_rand_init     seeds the PRNG once with $XSS_SEED.
     gettimeofday, time,
     usleep, screenhack_usleep
                      run on a virtual clock that starts at a fixed epoch
                      and only advances when the hack sleeps.  Each frame
                      therefore takes exactly the delay the hack asked for
                      (one 60 Hz frame if that is 0, as in the browser).
     load_image_async, load_image_async_simple
                      draw $XSS_IMAGE (a binary PPM) synchronously, the
                      way the web port's image provider does, instead of
                      forking xscreensaver-getimage.
     xscreensaver_function_table
                      is swapped for a copy whose draw_cb counts frames,
                      writes the window to $XSS_OUT-NNNN.ppm after each
                      frame listed in $XSS_FRAMES ("1,30,100"), and exits
                      after the last one.

   The web side does the same things in jwxyz-web.c (xss_test_mode) and
   test/run-wasm.js, so both sides see the same seed, clock and image.
 */

#include "screenhackI.h"
#include "grabclient.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifdef USE_GL
# include <GL/gl.h>
#endif

/* Must match XSS_TEST_EPOCH in src/jwxyz-web.c. */
/* 1e6 seconds (Jan 12 1970): small enough that time in milliseconds,
   tv_sec * 1000, still fits in 32 bits.  wasm32 has a 32-bit long and
   x86_64 a 64-bit one, so hacks that keep milliseconds in a long
   (spotlight, zoom: currentTimeInMs) wrapped on one side only. */
#define XSS_TEST_EPOCH 1000000LL

static long long vclock_us = XSS_TEST_EPOCH * 1000000LL;

int
__wrap_gettimeofday (struct timeval *tv, void *tz)
{
  (void) tz;
  tv->tv_sec  = vclock_us / 1000000;
  tv->tv_usec = vclock_us % 1000000;
  return 0;
}

time_t
__wrap_time (time_t *t)
{
  time_t now = (time_t) (vclock_us / 1000000);
  if (t) *t = now;
  return now;
}

int
__wrap_usleep (useconds_t us)
{
  vclock_us += us;
  return 0;
}

/* utils/usleep.h turns usleep() into this. */
void
__wrap_screenhack_usleep (unsigned long us)
{
  vclock_us += us;
}


extern void __real_ya_rand_init (unsigned int);

void
__wrap_ya_rand_init (unsigned int seed)
{
  static int seeded_p = 0;
  const char *s = getenv ("XSS_SEED");
  (void) seed;
  if (seeded_p) return;
  seeded_p = 1;
  __real_ya_rand_init (s ? (unsigned int) strtoul (s, 0, 10) : 1);
}


/* Images */

static unsigned char *
read_ppm (const char *file, int *wP, int *hP)
{
  FILE *f = fopen (file, "rb");
  int w, h, max;
  unsigned char *data;
  if (!f) { perror (file); exit (2); }
  if (3 != fscanf (f, "P6 %d %d %d", &w, &h, &max) || max != 255)
    { fprintf (stderr, "%s: not a P6 PPM\n", file); exit (2); }
  fgetc (f);
  data = malloc (w * h * 3);
  if (fread (data, 3, w * h, f) != (size_t) (w * h))
    { fprintf (stderr, "%s: short read\n", file); exit (2); }
  fclose (f);
  *wP = w; *hP = h;
  return data;
}

void
__wrap_load_image_async (Screen *screen, Window window, Drawable drawable,
                         void (*callback) (Screen *, Window, Drawable,
                                           const char *name,
                                           XRectangle *geom, void *closure),
                         void *closure)
{
  Display *dpy = DisplayOfScreen (screen);
  const char *file = getenv ("XSS_IMAGE");
  Window r;
  int x, y, iw, ih;
  unsigned int w, h, bw, d;
  XRectangle geom;
  XGCValues gcv;
  GC gc;

  XGetGeometry (dpy, drawable, &r, &x, &y, &w, &h, &bw, &d);
  gcv.foreground = BlackPixelOfScreen (screen);
  gc = XCreateGC (dpy, drawable, GCForeground, &gcv);
  XFillRectangle (dpy, drawable, gc, 0, 0, w, h);

  geom.x = 0; geom.y = 0; geom.width = w; geom.height = h;

  if (file && *file)
    {
      unsigned char *rgb = read_ppm (file, &iw, &ih);
      XWindowAttributes xgwa;
      XImage *img;
      int i, j;
      XGetWindowAttributes (dpy, window, &xgwa);
      img = XCreateImage (dpy, xgwa.visual, d, ZPixmap, 0, 0, iw, ih, 32, 0);
      img->data = malloc (img->bytes_per_line * ih);
      for (j = 0; j < ih; j++)
        for (i = 0; i < iw; i++)
          {
            unsigned char *p = rgb + (j * iw + i) * 3;
            XPutPixel (img, i, j, (p[0] << 16) | (p[1] << 8) | p[2]);
          }
      /* Centered, unscaled: test images are made the size of the window. */
      geom.x = ((int) w - iw) / 2;
      geom.y = ((int) h - ih) / 2;
      geom.width = iw;
      geom.height = ih;
      XPutImage (dpy, drawable, gc, img, 0, 0, geom.x, geom.y, iw, ih);
      XDestroyImage (img);
      free (rgb);
    }

  XFreeGC (dpy, gc);
  XSync (dpy, False);
  callback (screen, window, drawable, (file && *file) ? file : 0,
            &geom, closure);
}


/* load_image_async_simple() calls load_image_async() inside grabclient.o,
   which --wrap can't reach, so it is replaced too.  Same logic, minus the
   "Loading..." message: the image arrives at once and covers it anyway. */

struct async_load_state {
  Bool done_p;
  char *filename;
  XRectangle geom;
};

static void
simple_cb (Screen *screen, Window window, Drawable drawable,
           const char *name, XRectangle *geom, void *closure)
{
  async_load_state *state = (async_load_state *) closure;
  state->done_p = True;
  state->filename = (name ? strdup (name) : 0);
  state->geom = *geom;
}

async_load_state *
__wrap_load_image_async_simple (async_load_state *state, Screen *screen,
                                Window window, Drawable drawable,
                                char **filename_ret, XRectangle *geometry_ret)
{
  if (state && state->done_p)
    {
      if (filename_ret)
        *filename_ret = state->filename;
      else if (state->filename)
        free (state->filename);
      if (geometry_ret)
        *geometry_ret = state->geom;
      free (state);
      return 0;
    }
  else if (! state)
    {
      state = (async_load_state *) calloc (1, sizeof(*state));
      __wrap_load_image_async (screen, window, drawable, simple_cb, state);
    }
  return state;
}


/* Frame capture */

extern struct xscreensaver_function_table *__real_xscreensaver_function_table;
static struct xscreensaver_function_table table;
struct xscreensaver_function_table *__wrap_xscreensaver_function_table =
  &table;

static unsigned long (*real_draw) (Display *, Window, void *);
static int frame = 0;
static int last_frame = 0;
static char frames[10000];

static void
write_frame (Display *dpy, Window window, int n)
{
  const char *out = getenv ("XSS_OUT");
  XWindowAttributes xgwa;
  XImage *img;
  char file[1024];
  FILE *f;
  int x, y;

  XGetWindowAttributes (dpy, window, &xgwa);
# ifdef USE_GL
  glFinish ();
# endif
  XSync (dpy, False);
  img = XGetImage (dpy, window, 0, 0, xgwa.width, xgwa.height, ~0L, ZPixmap);
  snprintf (file, sizeof(file), "%s-%04d.ppm", out ? out : "frame", n);
  f = fopen (file, "wb");
  if (!f) { perror (file); exit (2); }
  fprintf (f, "P6\n%d %d\n255\n", xgwa.width, xgwa.height);
  for (y = 0; y < xgwa.height; y++)
    for (x = 0; x < xgwa.width; x++)
      {
        unsigned long p = XGetPixel (img, x, y);
        fputc ((p >> 16) & 0xFF, f);
        fputc ((p >>  8) & 0xFF, f);
        fputc ( p        & 0xFF, f);
      }
  fclose (f);
  XDestroyImage (img);
}

static unsigned long
counting_draw (Display *dpy, Window window, void *closure)
{
  unsigned long delay = real_draw (dpy, window, closure);
  /* As in jwxyz-web.c: a frame takes at least one 60 Hz frame. */
  if (delay == 0) vclock_us += 16667;
  frame++;
  if (frame < (int) sizeof(frames) && frames[frame])
    write_frame (dpy, window, frame);
  if (frame >= last_frame)
    exit (0);
  return delay;
}

static void (*real_setup) (struct xscreensaver_function_table *, void *);

/* xlockmore_setup() fills in draw_cb itself, so hook it again after. */
static void
hooked_setup (struct xscreensaver_function_table *xsft, void *arg)
{
  real_setup (xsft, arg);
  if (xsft->draw_cb != counting_draw)
    {
      real_draw = xsft->draw_cb;
      xsft->draw_cb = counting_draw;
    }
}

static void __attribute__((constructor))
init_hooks (void)
{
  const char *s = getenv ("XSS_FRAMES");
  table = *__real_xscreensaver_function_table;
  real_draw = table.draw_cb;
  table.draw_cb = counting_draw;
  real_setup = table.setup_cb;
  if (real_setup) table.setup_cb = hooked_setup;

  if (!s) s = "1";
  while (*s)
    {
      int n = atoi (s);
      if (n > 0 && n < (int) sizeof(frames))
        {
          frames[n] = 1;
          if (n > last_frame) last_frame = n;
        }
      while (*s && *s != ',') s++;
      if (*s == ',') s++;
    }
}
