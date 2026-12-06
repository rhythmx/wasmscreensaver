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
   lists still go through jwzgles when the list is replayed.

   The initial current color.  jwzgles keeps its own copy of the current
   color (what the glBegin fix above reads), in a calloc'ed state, so it
   starts out as (0, 0, 0, 0) instead of GL's (1, 1, 1, 1).  A hack that
   never calls glColor outside glBegin then drew black: atunnel, unlit.
   Set it the first time each state is made current.

   glColorMaterial.  jwzgles ignores it (GLES 1 color material always
   tracks ambient and diffuse); our emulation implements it, so pass it
   on. */

#define GL_CURRENT_COLOR 0x0B00
typedef float GLfloat;
typedef unsigned int GLenum;

void jwzgles_glGetFloatv (GLenum pname, GLfloat *params);
void jwzgles_glColor4fv (const GLfloat *v);
void glMaterialfv (GLenum face, GLenum pname, const GLfloat *v);  /* ours */
void glColorMaterial (GLenum face, GLenum mode);                  /* ours */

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
    GLfloat c[4];
    jwzgles_glGetFloatv (GL_CURRENT_COLOR, c);
    jwzgles_glColor4fv (c);
  }
}

void
__wrap_jwzgles_glEnd (void)
{
  in_begin = 0;
  __real_jwzgles_glEnd ();
}

void
__wrap_jwzgles_glMaterialfv (GLenum face, GLenum pname, const GLfloat *v)
{
  if (compiling_list || in_begin)
    __real_jwzgles_glMaterialfv (face, pname, v);
  else
    glMaterialfv (face, pname, v);
}
