/* Compiled once per hack with -DXSS_HACK=<name>: tells the web host
   (jwxyz-web.c) which function table this module runs. */

#include "screenhackI.h"

#define XSS_STR2(x) #x
#define XSS_STR(x) XSS_STR2(x)
#define XSS_CAT2(a,b) a ## b
#define XSS_CAT(a,b) XSS_CAT2(a,b)

extern struct xscreensaver_function_table
  XSS_CAT(XSS_HACK, _xscreensaver_function_table);

struct xscreensaver_function_table *xss_hack_table =
  &XSS_CAT(XSS_HACK, _xscreensaver_function_table);

const char *xss_hack_progname = XSS_STR(XSS_HACK);
