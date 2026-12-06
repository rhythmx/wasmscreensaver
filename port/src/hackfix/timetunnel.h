/* Forced into timetunnel (CFLAGS_timetunnel in the Makefile).

   Under HAVE_JWZGLES, timetunnel compiles out draw_sign() and draw_cyl()
   (glBlendColor with GL_CONSTANT_ALPHA blending, missing from GLES 1) and
   the logo_180 textures (not a power of 2), so the tardis, the head and
   the closing fade never appear: from about 9 s in the screen was black
   where native shows the vortex.  WebGL 2 has constant-color blending and
   NPOT textures, and jwzgles has gluScaleImage, so take the desktop code.
   xlockmoreI.h is included first because ModeInfo has a jwzgles_state
   member under HAVE_JWZGLES, which must keep its layout; jwzgles.h's
   glBegin etc. macros are already in place by then. */
#include "xlockmoreI.h"
#undef HAVE_JWZGLES

/* makecyl()'s end cap (in the display lists draw_cyl() calls) has a
   single glTexCoord, before its first vertex.  jwzgles_glEnd() then emits
   it as a glTexCoord outside glBegin, which goes into the list and makes
   jwzgles abort ("glTexCoord4fv outside glBegin") when the list is played.
   Passing every texture coordinate twice makes jwzgles take its per-vertex
   array path instead, which draws the same thing. */
#undef glTexCoord2f
#define glTexCoord2f(s, t) \
  (jwzgles_glTexCoord2f ((s), (t)), jwzgles_glTexCoord2f ((s), (t)))

/* jwzgles.h maps gluScaleImage to this, but jwzgles has none.  The
   desktop path uses it to scale logo_180 (180x180) to 128x128.  This
   averages the source area under each destination pixel, as GLU does when
   shrinking; only the GL_RGBA / GL_UNSIGNED_BYTE case timetunnel uses. */
static int
jwzgles_gluScaleImage (GLenum format, GLint wi, GLint hi, GLenum typein,
                       const void *datain, GLint wo, GLint ho,
                       GLenum typeout, void *dataout)
{
  const unsigned char *in = datain;
  unsigned char *out = dataout;
  if (format != GL_RGBA || typein != GL_UNSIGNED_BYTE ||
      typeout != GL_UNSIGNED_BYTE || wo <= 0 || ho <= 0)
    return GL_INVALID_ENUM;
  float sx = (float) wi / wo, sy = (float) hi / ho;
  for (int y = 0; y < ho; y++)
    for (int x = 0; x < wo; x++) {
      float x0 = x * sx, x1 = x0 + sx, y0 = y * sy, y1 = y0 + sy;
      float acc[4] = { 0, 0, 0, 0 }, area = 0;
      for (int j = (int) y0; j < y1 && j < hi; j++) {
        float fy = (j + 1 < y1 ? j + 1 : y1) - (j > y0 ? j : y0);
        for (int i = (int) x0; i < x1 && i < wi; i++) {
          float f = fy * ((i + 1 < x1 ? i + 1 : x1) - (i > x0 ? i : x0));
          const unsigned char *p = in + 4 * (j * wi + i);
          for (int c = 0; c < 4; c++) acc[c] += f * p[c];
          area += f;
        }
      }
      for (int c = 0; c < 4; c++)
        out[4 * (y * wo + x) + c] =
          (unsigned char) (area > 0 ? acc[c] / area + 0.5f : 0);
    }
  return 0;
}
