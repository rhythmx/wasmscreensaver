/* Fix for upstream utils/xft.c, jwxyz's stand-in for Xft, applied with
   the linker's --wrap (XFT_WRAPS in the Makefile) so upstream stays
   untouched.

   Bold and italic fonts.  font-retry.c turns a resource like
   "sans-serif bold 48" into the Xft name "sans-serif-48:style=Bold", and
   hands it to XftNameParse.  xft.c's XftFontOpenPattern then ignores
   everything after the ':' and looks for " bold", " italic" or
   " oblique" in the family instead, so every styled font came out
   regular (carousel's "Loading..." title, ...).  Fold the style back into
   the family: "sans-serif bold-48". */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct _XftPattern XftPattern;
XftPattern *__real_XftNameParse (const char *name);

XftPattern *
__wrap_XftNameParse (const char *name)
{
  const char *colon = name ? strchr (name, ':') : NULL;
  const char *style = colon ? strstr (colon, ":style=") : NULL;
  if (!style) return __real_XftNameParse (name);

  style += 7;
  size_t slen = strcspn (style, ":");
  char st[100];
  snprintf (st, sizeof(st), "%.*s", (int) slen, style);

  /* "Family-NN" before the ':' */
  size_t flen = colon - name;
  const char *dash = NULL;
  for (const char *s = name; s < colon; s++)
    if (*s == '-') dash = s;
  if (!dash) dash = colon;

  char *out = malloc (flen + 40);
  sprintf (out, "%.*s%s%s%s%.*s",
           (int) (dash - name), name,
           strcasestr (st, "bold")    ? " bold"    : "",
           strcasestr (st, "italic")  ? " italic"  : "",
           strcasestr (st, "oblique") ? " oblique" : "",
           (int) (colon - dash), dash);
  XftPattern *p = __real_XftNameParse (out);
  free (out);
  return p;
}
