/* Fixes for upstream jwxyz/jwzgles.c, applied with the linker's --wrap
   (see JWZGLES_WRAPS in the Makefile), so upstream stays untouched.

   glColor inside glBegin/glEnd.  jwzgles records each vertex with the
   "current color of the vertex set" (state->set.ccolor), which only
   glColor calls *inside* glBegin update; glColor outside glBegin goes to
   GL but not there.  So in

     glColor3fv (a);
     glBegin (GL_LINES);
       glVertex3f (...); glVertex3f (...);      <- should be a
       glColor3fv (b);
       glVertex3f (...); glVertex3f (...);      <- b
     glEnd ();

   the first two vertices get whatever color the *previous* glBegin ended
   with (circuit's grid: every line got the dim edge color).  Starting
   each immediate-mode glBegin with the current color fixes that; if no
   other color follows, glEnd still draws with one color, as before.
   Normals likewise: superquadrics (glNormal3f before glBegin, more
   inside) came out in facets.  (Not texture coordinates: a lone one
   makes jwzgles_glEnd() call glTexCoord outside glBegin, which it
   rejects.)
   Inside a display list being compiled the current color isn't known
   (glColor is recorded, not run), and an extra glColor there would end up
   in the list, so lists are left alone.

   glMaterial outside glBegin/glEnd.  Real GLES 1 drops material colors
   for vertices replayed from lists, so jwzgles turns glMaterial(GL_FRONT,
   GL_DIFFUSE or GL_AMBIENT, c) into glEnable(GL_COLOR_MATERIAL) +
   glColor(c), and GL_FRONT into GL_FRONT_AND_BACK.  COLOR_MATERIAL in
   GLES 1 tracks ambient *and* diffuse, so a hack that sets only its
   diffuse color got that color as its ambient too (cage was a third
   brighter than native), one that sets only GL_AMBIENT lost its diffuse
   color, and COLOR_MATERIAL then stayed on for every later glColor.  Our
   GLES 1 emulation (gles1-webgl2.c) keeps materials as GL does, so
   immediate-mode calls go straight to it.  Calls recorded in display
   lists still go through jwzgles when the list is replayed; the
   emulation spots and undoes that side effect (jwzgles_material_quirk
   in gles1-webgl2.c), which needs to know when jwzgles_glEnd or
   glCallList is running (gles1_in_jwzgles_end).

   The initial current color.  jwzgles keeps its own copy of the current
   color (what the glBegin fix above reads), in a calloc'ed state, so it
   starts out as (0, 0, 0, 0) instead of GL's (1, 1, 1, 1).  A hack that
   never calls glColor outside glBegin then drew black: atunnel, unlit.
   Set it the first time each state is made current.

   glTexGen.  jwzgles generates GL_OBJECT_LINEAR coordinates on the CPU
   only, and asserts on GL_SPHERE_MAP.  Our emulation does all three in
   its shaders (see glTexGenfv there), so glTexGen goes to both (jwzgles
   applies it at once, never in a list, so its own copy stays in step)
   and glEnable/glDisable(GL_TEXTURE_GEN_*) go to ours only, so that
   jwzgles never generates them itself.  Inside a display list (where
   flyingtoasters sets up its sphere-mapped chrome) jwzgles can only
   record its own functions; glTexParameterf is one that reaches our
   emulation when replayed, so the enable or mode is recorded as that,
   on a made-up target that gles1-webgl2.c's tex_param picks out.

   Mipmaps.  jwzgles turns mipmapped minification filters into plain
   ones, since its gluBuild2DMipmaps only makes level 0.  Our emulation
   builds the mipmaps (see maybe_mipmap there), so pass the filter on.

   glColorMaterial.  jwzgles ignores it (GLES 1 color material always
   tracks ambient and diffuse); our emulation implements it, so pass it
   on. */

#define GL_CURRENT_COLOR 0x0B00
#define GL_CURRENT_NORMAL 0x0B02
typedef float GLfloat;
typedef unsigned int GLenum;

void glGetFloatv (GLenum pname, GLfloat *params);                /* ours */
void jwzgles_glColor4fv (const GLfloat *v);
void jwzgles_glNormal3fv (const GLfloat *v);
extern int gles1_in_jwzgles_end;                                 /* ours */
void __real_jwzgles_glCallList (int id);
void glMaterialfv (GLenum face, GLenum pname, const GLfloat *v);  /* ours */
void glColorMaterial (GLenum face, GLenum mode);                  /* ours */
void glTexGenfv (GLenum coord, GLenum pname, const GLfloat *v);   /* ours */
void glEnable (GLenum cap);                                       /* ours */
void glDisable (GLenum cap);                                      /* ours */
void __real_jwzgles_glTexGenfv (GLenum, GLenum, const GLfloat *);
void __real_jwzgles_glTexGeni (GLenum, GLenum, int);
void __real_jwzgles_glEnable (GLenum);
void __real_jwzgles_glTexParameterf (GLenum, GLenum, GLfloat);
void __real_jwzgles_glTexParameteri (GLenum, GLenum, GLenum);
void glTexParameterf (GLenum, GLenum, GLfloat);                   /* ours */
void __real_jwzgles_glDisable (GLenum);

void
__wrap_jwzgles_glColorMaterial (GLenum face, GLenum mode)
{
  glColorMaterial (face, mode);
}

void __real_jwzgles_glBegin (int mode);
void __real_jwzgles_glEnd (void);
void __real_jwzgles_glMaterialfv (GLenum face, GLenum pname,
                                  const GLfloat *v);
void __real_jwzgles_glNewList (int id, int mode);
void __real_jwzgles_glEndList (void);

void __real_jwzgles_make_current (void *state);

static int compiling_list, in_begin;

void
__wrap_jwzgles_make_current (void *state)
{
  static void *seen[16];
  static int nseen;
  __real_jwzgles_make_current (state);
  if (!state) return;
  for (int i = 0; i < nseen; i++)
    if (seen[i] == state) return;
  if (nseen < 16) seen[nseen++] = state;
  static const GLfloat white[4] = { 1, 1, 1, 1 };
  jwzgles_glColor4fv (white);
}

void
__wrap_jwzgles_glNewList (int id, int mode)
{
  compiling_list = 1;
  __real_jwzgles_glNewList (id, mode);
}

void
__wrap_jwzgles_glEndList (void)
{
  __real_jwzgles_glEndList ();
  compiling_list = 0;
}

void
__wrap_jwzgles_glBegin (int mode)
{
  __real_jwzgles_glBegin (mode);
  in_begin = 1;
  if (!compiling_list) {
    GLfloat c[4], n[3];
    /* Our emulation's current values, not jwzgles' copy of the color:
       they differ after jwzgles_material_quirk (gles1-webgl2.c) has put
       the color back. */
    glGetFloatv (GL_CURRENT_COLOR, c);
    glGetFloatv (GL_CURRENT_NORMAL, n);
    jwzgles_glColor4fv (c);
    jwzgles_glNormal3fv (n);
  }
}

void
__wrap_jwzgles_glEnd (void)
{
  in_begin = 0;
  gles1_in_jwzgles_end++;
  __real_jwzgles_glEnd ();
  gles1_in_jwzgles_end--;
}

void
__wrap_jwzgles_glCallList (int id)
{
  gles1_in_jwzgles_end++;
  __real_jwzgles_glCallList (id);
  gles1_in_jwzgles_end--;
}

void
__wrap_jwzgles_glMaterialfv (GLenum face, GLenum pname, const GLfloat *v)
{
  if (compiling_list)
    __real_jwzgles_glMaterialfv (face, pname, v);
  else if (in_begin) {
    /* jwzgles makes it this vertex's color; in GL it also sets the
       material for everything after (antinspect's ground triangles). */
    __real_jwzgles_glMaterialfv (face, pname, v);
    glMaterialfv (face, pname, v);
  } else
    glMaterialfv (face, pname, v);
}

#define GL_TEXTURE_GEN_S     0x0C60
#define GL_TEXTURE_GEN_Q     0x0C63
#define GL_TEXTURE_GEN_MODE  0x2500
#define GL_TEXTURE_1D        0x0DE0
#define GL_TEXTURE_2D        0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define XSS_LIST_TEXGEN_ENABLE 0x7E70   /* shared with gles1-webgl2.c */
#define XSS_LIST_TEXGEN_MODE   0x7E71

void
__wrap_jwzgles_glTexGenfv (GLenum coord, GLenum pname, const GLfloat *v)
{
  __real_jwzgles_glTexGenfv (coord, pname, v);
  if (compiling_list && pname == GL_TEXTURE_GEN_MODE)
    __real_jwzgles_glTexParameterf (XSS_LIST_TEXGEN_MODE, coord, v[0]);
  else
    glTexGenfv (coord, pname, v);
}

void
__wrap_jwzgles_glTexGeni (GLenum coord, GLenum pname, int v)
{
  GLfloat f = v;
  __wrap_jwzgles_glTexGenfv (coord, pname, &f);
}

static void
texgen_enable (GLenum cap, int on)
{
  if (compiling_list)
    __real_jwzgles_glTexParameterf (XSS_LIST_TEXGEN_ENABLE, cap, on);
  else if (on)
    glEnable (cap);
  else
    glDisable (cap);
}

void
__wrap_jwzgles_glEnable (GLenum cap)
{
  if (cap >= GL_TEXTURE_GEN_S && cap <= GL_TEXTURE_GEN_Q)
    texgen_enable (cap, 1);
  else
    __real_jwzgles_glEnable (cap);
}

void
__wrap_jwzgles_glDisable (GLenum cap)
{
  if (cap >= GL_TEXTURE_GEN_S && cap <= GL_TEXTURE_GEN_Q)
    texgen_enable (cap, 0);
  else
    __real_jwzgles_glDisable (cap);
}

void
__wrap_jwzgles_glTexParameterf (GLenum target, GLenum pname, GLfloat v)
{
  if (pname == GL_TEXTURE_MIN_FILTER && !compiling_list)
    glTexParameterf (target == GL_TEXTURE_1D ? GL_TEXTURE_2D : target,
                     pname, v);
  else
    __real_jwzgles_glTexParameterf (target, pname, v);
}

void
__wrap_jwzgles_glTexParameteri (GLenum target, GLenum pname, GLenum v)
{
  __wrap_jwzgles_glTexParameterf (target, pname, v);
}
