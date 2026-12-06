/* Replaces upstream hacks/glx/texfont.c in libxss (same basename, so
   tools/gen-hacklist.py still treats it as common code; see also
   src/gltrackball.c): that file as a desktop build compiles it.

   1. Without HAVE_ANDROID.  On Android, texfont skips
      glAlphaFunc(GL_GREATER, 0.01) ("WTF: invalid operation" there), so
      GL_ALPHA_TEST passes everything and the transparent parts of every
      text quad write depth; it skips saving and restoring
      GL_UNPACK_ROW_LENGTH; and print_texture_label moves corner labels
      in by two ascents for phones' rounded screen corners.  None of that
      applies here.  screenhackI.h is included first, with HAVE_ANDROID
      still set, so every header sees the same configuration as the rest
      of the port.

   2. Mipmapped, as on desktop.  Native texfont builds its glyph textures
      with gluBuild2DMipmaps and draws them with GL_LINEAR_MIPMAP_LINEAR;
      under HAVE_JWZGLES it turns mipmaps off ("wasteful for no benefit"),
      so text shrunk on screen (gibson's towers, ...) sparkles instead of
      fading to grey.  HAVE_JWZGLES must stay (GL_INTENSITY, polygon
      modes), so instead build the mipmaps after each glyph upload and
      ask for the mipmapped minification filter. */
#include "screenhackI.h"
#undef HAVE_ANDROID

static void
texfont_tex_image_2d (GLenum target, GLint level, GLint iformat,
                      GLsizei w, GLsizei h, GLint border, GLenum format,
                      GLenum type, const void *data)
{
  glTexImage2D (target, level, iformat, w, h, border, format, type, data);
  if (level == 0) glGenerateMipmap (target);
}

static void
texfont_tex_parameteri (GLenum target, GLenum pname, GLint v)
{
  if (pname == GL_TEXTURE_MIN_FILTER && v == GL_LINEAR)
    v = GL_LINEAR_MIPMAP_LINEAR;
  glTexParameteri (target, pname, v);
}

#undef glTexImage2D
#define glTexImage2D texfont_tex_image_2d
#undef glTexParameteri
#define glTexParameteri texfont_tex_parameteri
#include "hacks/glx/texfont.c"
