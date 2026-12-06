/* wasmscreensaver: OpenGL ES 1.1 fixed-function pipeline on WebGL 2.
 *
 * Upstream draws everything through GLES 1: jwxyz-gl.c renders Xlib calls
 * with it, and jwzgles.c turns the GL hacks' OpenGL 1.x into it.  WebGL 2
 * is GLES 3, which has no fixed-function pipeline, so this file provides
 * one: matrix stacks, client-side vertex arrays, per-vertex lighting,
 * materials, texture environments, fog, alpha test, flat shading, user
 * clip planes and point size, implemented with generated shaders.
 *
 * GLES 1-only entry points (glMatrixMode, glLightfv, glVertexPointer, ...)
 * are defined here directly.  Entry points that exist in both GLES 1 and
 * WebGL but behave differently (glEnable, glDrawArrays, glTexImage2D, ...)
 * are intercepted with the linker's --wrap: calls land in __wrap_glFoo,
 * which handles the fixed-function part and forwards the rest to
 * __real_glFoo, Emscripten's WebGL binding.  See WRAPPED_GL in Makefile.
 *
 * Lighting follows the OpenGL ES 1.1 specification, section 2.12, per
 * vertex as the fixed-function pipeline does.
 *
 * Copyright © 2026 the wasmscreensaver authors.  Same license as
 * xscreensaver:
 *
 * Permission to use, copy, modify, distribute, and sell this software and its
 * documentation for any purpose is hereby granted without fee, provided that
 * the above copyright notice appear in all copies and that both that
 * copyright notice and this permission notice appear in supporting
 * documentation.  No representations are made about the suitability of this
 * software for any purpose.  It is provided "as is" without express or
 * implied warranty.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <stdarg.h>
#include <GLES3/gl3.h>

/* GLES 1 enums that are not in the GLES 3 header. */
#define GL_MODELVIEW               0x1700
#define GL_PROJECTION              0x1701
#define GL_TEXTURE                 0x1702
#define GL_MATRIX_MODE             0x0BA0
#define GL_MODELVIEW_MATRIX        0x0BA6
#define GL_PROJECTION_MATRIX       0x0BA7
#define GL_TEXTURE_MATRIX          0x0BA8
#define GL_MAX_MODELVIEW_STACK_DEPTH  0x0D36
#define GL_MAX_PROJECTION_STACK_DEPTH 0x0D38
#define GL_MAX_TEXTURE_STACK_DEPTH 0x0D39
#define GL_MAX_LIGHTS              0x0D31
#define GL_MAX_CLIP_PLANES         0x0D32
#define GL_MAX_TEXTURE_UNITS       0x84E2
#define GL_CLIENT_ACTIVE_TEXTURE   0x84E1
#define GL_STACK_OVERFLOW          0x0503
#define GL_STACK_UNDERFLOW         0x0504

#define GL_VERTEX_ARRAY            0x8074
#define GL_NORMAL_ARRAY            0x8075
#define GL_COLOR_ARRAY             0x8076
#define GL_TEXTURE_COORD_ARRAY     0x8078
#define GL_POINT_SIZE_ARRAY_OES    0x8B9C

#define GL_LIGHTING                0x0B50
#define GL_LIGHT0                  0x4000
#define GL_COLOR_MATERIAL          0x0B57
#define GL_NORMALIZE               0x0BA1
#define GL_RESCALE_NORMAL          0x803A
#define GL_FOG                     0x0B60
#define GL_ALPHA_TEST              0x0BC0
#define GL_CLIP_PLANE0             0x3000
#define GL_POINT_SMOOTH            0x0B10
#define GL_LINE_SMOOTH             0x0B20
#define GL_POLYGON_SMOOTH          0x0B41
#define GL_MULTISAMPLE             0x809D
#define GL_SAMPLE_ALPHA_TO_ONE     0x809F
#define GL_COLOR_LOGIC_OP          0x0BF2
#define GL_COPY                    0x1503
#define GL_POINT_SPRITE_OES        0x8861
#define GL_TEXTURE_GEN_S           0x0C60
#define GL_TEXTURE_GEN_T           0x0C61
#define GL_TEXTURE_GEN_R           0x0C62
#define GL_TEXTURE_GEN_Q           0x0C63
#define GL_LINE_STIPPLE            0x0B24
#define GL_POLYGON_STIPPLE         0x0B42
#define GL_AUTO_NORMAL             0x0D80
#define GL_TEXTURE_1D              0x0DE0

#define GL_AMBIENT                 0x1200
#define GL_DIFFUSE                 0x1201
#define GL_SPECULAR                0x1202
#define GL_POSITION                0x1203
#define GL_SPOT_DIRECTION          0x1204
#define GL_SPOT_EXPONENT           0x1205
#define GL_SPOT_CUTOFF             0x1206
#define GL_CONSTANT_ATTENUATION    0x1207
#define GL_LINEAR_ATTENUATION      0x1208
#define GL_QUADRATIC_ATTENUATION   0x1209
#define GL_EMISSION                0x1600
#define GL_SHININESS               0x1601
#define GL_AMBIENT_AND_DIFFUSE     0x1602
#define GL_LIGHT_MODEL_LOCAL_VIEWER 0x0B51
#define GL_LIGHT_MODEL_TWO_SIDE    0x0B52
#define GL_LIGHT_MODEL_AMBIENT     0x0B53
#define GL_LIGHT_MODEL_COLOR_CONTROL 0x81F8

#define GL_FLAT                    0x1D00
#define GL_SMOOTH                  0x1D01
#define GL_SHADE_MODEL             0x0B54

#define GL_FOG_DENSITY             0x0B62
#define GL_FOG_START               0x0B63
#define GL_FOG_END                 0x0B64
#define GL_FOG_MODE                0x0B65
#define GL_FOG_COLOR               0x0B66
#define GL_EXP                     0x0800
#define GL_EXP2                    0x0801

#define GL_TEXTURE_ENV             0x2300
#define GL_TEXTURE_ENV_MODE        0x2200
#define GL_TEXTURE_ENV_COLOR       0x2201
#define GL_MODULATE                0x2100
#define GL_DECAL                   0x2101
#define GL_ADD                     0x0104
#define GL_COMBINE                 0x8570
#define GL_S                       0x2000
#define GL_T                       0x2001
#define GL_TEXTURE_GEN_MODE        0x2500
#define GL_OBJECT_PLANE            0x2501
#define GL_EYE_PLANE               0x2502
#define GL_EYE_LINEAR              0x2400
#define GL_OBJECT_LINEAR           0x2401
#define GL_SPHERE_MAP              0x2402
#define GL_GENERATE_MIPMAP         0x8191
#define GL_POINT_SIZE              0x0B11
#define GL_CURRENT_COLOR           0x0B00
#define GL_CURRENT_NORMAL          0x0B02
#define GL_PERSPECTIVE_CORRECTION_HINT 0x0C50
#define GL_POINT_SMOOTH_HINT       0x0C51
#define GL_LINE_SMOOTH_HINT        0x0C52
#define GL_POLYGON_SMOOTH_HINT     0x0C53
#define GL_FOG_HINT                0x0C54

#define GL_INTENSITY               0x8049
#define GL_BGRA_EXT                0x80E1

#define MAX_LIGHTS   8
#define MAX_CLIP     6
#define MAX_UNITS    2
#define MV_DEPTH     32
#define PROJ_DEPTH   8
#define TEX_DEPTH    8

/* Generic attribute locations used by the fixed-function shaders. */
enum { A_POS, A_COLOR, A_NORMAL, A_TEX0, A_TEX1, A_COUNT };
/* Only in wide-line draws (see draw_wide_lines): the line's other
   endpoint, and which side of the line this corner is on. */
enum { A_LOTHER = A_COUNT, A_LSIDE };

/* WebGL entry points we intercept; see the file comment. */
#define REAL(name) __real_##name
#define WRAP(name) __wrap_##name
void REAL(glEnable) (GLenum);
void REAL(glDisable) (GLenum);
GLboolean REAL(glIsEnabled) (GLenum);
void REAL(glDrawArrays) (GLenum, GLint, GLsizei);
void REAL(glDrawElements) (GLenum, GLsizei, GLenum, const void *);
void REAL(glGetIntegerv) (GLenum, GLint *);
void REAL(glGetFloatv) (GLenum, GLfloat *);
void REAL(glGetBooleanv) (GLenum, GLboolean *);
void REAL(glTexImage2D) (GLenum, GLint, GLint, GLsizei, GLsizei, GLint,
                         GLenum, GLenum, const void *);
void REAL(glTexSubImage2D) (GLenum, GLint, GLint, GLint, GLsizei, GLsizei,
                            GLenum, GLenum, const void *);
void REAL(glCopyTexImage2D) (GLenum, GLint, GLenum, GLint, GLint,
                             GLsizei, GLsizei, GLint);
void REAL(glCopyTexSubImage2D) (GLenum, GLint, GLint, GLint, GLint, GLint,
                                GLsizei, GLsizei);
void REAL(glTexParameteri) (GLenum, GLenum, GLint);
void REAL(glTexParameterf) (GLenum, GLenum, GLfloat);
void REAL(glTexParameteriv) (GLenum, GLenum, const GLint *);
void REAL(glTexParameterfv) (GLenum, GLenum, const GLfloat *);
void REAL(glBindTexture) (GLenum, GLuint);
void REAL(glActiveTexture) (GLenum);
void REAL(glDeleteTextures) (GLsizei, const GLuint *);
void REAL(glHint) (GLenum, GLenum);
void REAL(glBindBuffer) (GLenum, GLuint);
void REAL(glUseProgram) (GLuint);
void REAL(glBindVertexArray) (GLuint);
void REAL(glBlitFramebuffer) (GLint, GLint, GLint, GLint, GLint, GLint,
                              GLint, GLint, GLbitfield, GLenum);
const GLubyte *REAL(glGetString) (GLenum);
void REAL(glLineWidth) (GLfloat);
void REAL(glPixelStorei) (GLenum, GLint);


/* jwxyz-gl.c flips between texture units around every Xlib call.  The
   active unit only matters to calls that act on "the bound texture", so
   apply it lazily, right before one of those. */
static GLenum active_wanted = GL_TEXTURE0, active_real = GL_TEXTURE0;

static void
sync_active (void)
{
  if (active_wanted != active_real) {
    REAL(glActiveTexture) (active_wanted);
    active_real = active_wanted;
  }
}

/***************************************************************************
  State
 */

typedef struct { GLfloat m[16]; } mat4;

typedef struct {
  GLboolean enabled;
  GLint size;
  GLenum type;
  GLsizei stride;
  const void *ptr;     /* client pointer, or offset into buffer */
  GLuint buffer;       /* ARRAY_BUFFER bound at glXPointer time, or 0 */
} client_array;

typedef struct {
  GLfloat ambient[4], diffuse[4], specular[4], position[4];
  GLfloat spot_dir[3], spot_exp, spot_cutoff;
  GLfloat atten[3];
} light;

typedef struct {
  GLfloat ambient[4], diffuse[4], specular[4], emission[4], shininess;
} material;

typedef struct {
  GLboolean tex2d;            /* glEnable(GL_TEXTURE_2D) on this unit */
  GLenum env_mode;
  GLfloat env_color[4];
  GLuint bound;               /* texture bound to TEXTURE_2D */
  /* glTexGen, for s and t: on, mode, object and eye planes */
  GLboolean gen_on[2];
  GLenum gen_mode[2];
  GLfloat gen_obj[2][4], gen_eye[2][4];
  mat4 stack[TEX_DEPTH];
  int depth;
} tex_unit;

/* Per-texture info we need for texture environments and mipmaps. */
/* has_image: level 0 has been specified.  A texture without one is
   incomplete, and GL 1.x then draws as if texturing were off on that unit,
   where WebGL samples opaque black (atunnel generates 10 names, loads 6,
   and may start on an empty one: native draws it untextured). */
/* mip_filter: its GL_TEXTURE_MIN_FILTER uses mipmaps (GL's default does);
   own_levels: the app has specified levels above 0 itself; mips_stale:
   level 0 changed since the mipmaps were last built.  See maybe_mipmap. */
typedef struct { GLuint id; GLenum format; GLboolean gen_mipmap, has_image;
                 GLboolean mip_filter, own_levels, mips_stale;
                 GLfloat lod_bias; } tex_info;

typedef struct program program;

static struct {
  int initted;
  GLenum matrix_mode;
  mat4 mv[MV_DEPTH], proj[PROJ_DEPTH];
  int mv_depth, proj_depth;

  GLfloat color[4], normal[3], texcoord[MAX_UNITS][4];
  client_array vertex, color_a, normal_a, texc[MAX_UNITS];
  int client_active;          /* glClientActiveTexture unit */
  int active;                 /* glActiveTexture unit */

  GLboolean lighting, light_on[MAX_LIGHTS], color_material, normalize;
  GLboolean two_side, line_smooth;
  GLenum cm_face, cm_mode;      /* glColorMaterial */
  /* See jwzgles_material_quirk(). */
  GLboolean cm_auto;          /* color_material is only jwzgles' doing */
  int cm_seq;                 /* progress through its call sequence */
  GLfloat cm_prev_color[4];
  GLfloat model_ambient[4];
  light lights[MAX_LIGHTS];
  material mat[2];            /* front, back */

  GLenum shade_model;
  GLboolean fog;
  GLenum fog_mode;
  GLfloat fog_density, fog_start, fog_end, fog_color[4];
  GLboolean alpha_test;
  GLenum alpha_func;
  GLfloat alpha_ref;
  GLboolean clip_on[MAX_CLIP];
  GLfloat clip_eq[MAX_CLIP][4];  /* eye space */
  GLfloat point_size;
  GLfloat line_width;         /* as set; WebGL only draws 1 */
  int wide;                   /* inside draw_wide_lines */
  client_array lother, lside;
  GLboolean logic_on;
  GLenum logic_op;

  tex_unit units[MAX_UNITS];
  tex_info *textures;
  int ntextures, textures_size;

  GLuint array_buffer;        /* the app's GL_ARRAY_BUFFER binding */
  GLuint element_buffer;      /* GL_ELEMENT_ARRAY_BUFFER of the app's VAO */
  GLuint vao0_element_buffer; /* ... of the default VAO */
  GLuint user_vao;            /* VAO bound by the app (0 = default) */
  GLuint user_program;        /* program bound by the app via glUseProgram */
  GLuint current_program;     /* what WebGL actually has bound */

  GLuint vao, stream_vbo, stream_ibo;
  GLsizeiptr vbo_size, vbo_used, ibo_size, ibo_used;

  unsigned gen;               /* bumps on any uniform-affecting change */
  program *programs;
  int nprograms, programs_size;
  char *extensions;
} S;

static void
ff_init (void)
{
  if (S.initted) return;
  S.initted = 1;
  S.matrix_mode = GL_MODELVIEW;
  for (int i = 0; i < 16; i++) {
    float v = (i % 5 == 0) ? 1 : 0;
    S.mv[0].m[i] = S.proj[0].m[i] = v;
    for (int u = 0; u < MAX_UNITS; u++) S.units[u].stack[0].m[i] = v;
  }
  S.color[0] = S.color[1] = S.color[2] = S.color[3] = 1;
  S.normal[2] = 1;
  for (int u = 0; u < MAX_UNITS; u++) {
    S.texcoord[u][3] = 1;
    S.units[u].env_mode = GL_MODULATE;
  }
  S.vertex.size = 4; S.vertex.type = GL_FLOAT;
  S.color_a.size = 4; S.color_a.type = GL_FLOAT;
  S.normal_a.size = 3; S.normal_a.type = GL_FLOAT;
  for (int u = 0; u < MAX_UNITS; u++) {
    S.texc[u].size = 4; S.texc[u].type = GL_FLOAT;
  }
  S.model_ambient[0] = S.model_ambient[1] = S.model_ambient[2] = 0.2f;
  S.model_ambient[3] = 1;
  for (int i = 0; i < MAX_LIGHTS; i++) {
    light *l = &S.lights[i];
    l->ambient[3] = 1;
    if (i == 0) {
      l->diffuse[0] = l->diffuse[1] = l->diffuse[2] = l->diffuse[3] = 1;
      l->specular[0] = l->specular[1] = l->specular[2] = l->specular[3] = 1;
    } else {
      l->diffuse[3] = l->specular[3] = 1;
    }
    l->position[2] = 1;
    l->spot_dir[2] = -1;
    l->spot_cutoff = 180;
    l->atten[0] = 1;
  }
  for (int f = 0; f < 2; f++) {
    material *m = &S.mat[f];
    m->ambient[0] = m->ambient[1] = m->ambient[2] = 0.2f; m->ambient[3] = 1;
    m->diffuse[0] = m->diffuse[1] = m->diffuse[2] = 0.8f; m->diffuse[3] = 1;
    m->specular[3] = 1;
    m->emission[3] = 1;
  }
  S.shade_model = GL_SMOOTH;
  S.fog_mode = GL_EXP;
  S.fog_density = 1;
  S.fog_end = 1;
  S.alpha_func = GL_ALWAYS;
  S.point_size = 1;
  S.line_width = 1;
  S.cm_face = GL_FRONT_AND_BACK;
  S.cm_mode = GL_AMBIENT_AND_DIFFUSE;
  for (int u = 0; u < MAX_UNITS; u++)
    for (int c = 0; c < 2; c++) {
      S.units[u].gen_mode[c] = GL_EYE_LINEAR;
      S.units[u].gen_obj[c][c] = S.units[u].gen_eye[c][c] = 1;
    }
  S.logic_op = GL_COPY;
}

static void
ff_warn_once (const char *what)
{
  /* A small fixed table is plenty: these are rare. */
  static const char *seen[64];
  static int nseen;
  for (int i = 0; i < nseen; i++) if (seen[i] == what) return;
  if (nseen < 64) seen[nseen++] = what;
  fprintf (stderr, "gles1: unsupported: %s\n", what);
}


/***************************************************************************
  Matrices
 */

static mat4 *
cur_matrix (void)
{
  ff_init();
  switch (S.matrix_mode) {
  case GL_PROJECTION: return &S.proj[S.proj_depth];
  case GL_TEXTURE: {
    tex_unit *u = &S.units[S.active];
    return &u->stack[u->depth];
  }
  default: return &S.mv[S.mv_depth];
  }
}

static void
mat_mul (GLfloat *r, const GLfloat *a, const GLfloat *b)   /* r = a * b */
{
  GLfloat t[16];
  for (int c = 0; c < 4; c++)
    for (int rr = 0; rr < 4; rr++)
      t[c*4+rr] = a[0*4+rr]*b[c*4+0] + a[1*4+rr]*b[c*4+1] +
                  a[2*4+rr]*b[c*4+2] + a[3*4+rr]*b[c*4+3];
  memcpy (r, t, sizeof(t));
}

static void
mult_cur (const GLfloat *m)
{
  mat4 *c = cur_matrix();
  mat_mul (c->m, c->m, m);
  S.gen++;
}

void glMatrixMode (GLenum mode) { ff_init(); S.matrix_mode = mode; }

void
glLoadIdentity (void)
{
  mat4 *c = cur_matrix();
  for (int i = 0; i < 16; i++) c->m[i] = (i % 5 == 0) ? 1 : 0;
  S.gen++;
}

void
glLoadMatrixf (const GLfloat *m)
{
  memcpy (cur_matrix()->m, m, sizeof(GLfloat) * 16);
  S.gen++;
}

void glMultMatrixf (const GLfloat *m) { mult_cur (m); }

void
glPushMatrix (void)
{
  ff_init();
  int *d, max; mat4 *st;
  switch (S.matrix_mode) {
  case GL_PROJECTION: d = &S.proj_depth; st = S.proj; max = PROJ_DEPTH; break;
  case GL_TEXTURE: d = &S.units[S.active].depth;
                   st = S.units[S.active].stack; max = TEX_DEPTH; break;
  default: d = &S.mv_depth; st = S.mv; max = MV_DEPTH; break;
  }
  if (*d + 1 >= max) { ff_warn_once ("matrix stack overflow"); return; }
  st[*d + 1] = st[*d];
  (*d)++;
}

void
glPopMatrix (void)
{
  ff_init();
  int *d;
  switch (S.matrix_mode) {
  case GL_PROJECTION: d = &S.proj_depth; break;
  case GL_TEXTURE: d = &S.units[S.active].depth; break;
  default: d = &S.mv_depth; break;
  }
  if (*d == 0) { ff_warn_once ("matrix stack underflow"); return; }
  (*d)--;
  S.gen++;
}

void
glTranslatef (GLfloat x, GLfloat y, GLfloat z)
{
  GLfloat m[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1 };
  mult_cur (m);
}

void
glScalef (GLfloat x, GLfloat y, GLfloat z)
{
  GLfloat m[16] = { x,0,0,0, 0,y,0,0, 0,0,z,0, 0,0,0,1 };
  mult_cur (m);
}

void
glRotatef (GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
  double len = sqrt ((double) x*x + (double) y*y + (double) z*z);
  if (len == 0) return;
  x /= len; y /= len; z /= len;
  double a = angle * M_PI / 180.0;
  float c = cos (a), s = sin (a), t = 1 - c;
  GLfloat m[16] = {
    t*x*x + c,   t*x*y + s*z, t*x*z - s*y, 0,
    t*x*y - s*z, t*y*y + c,   t*y*z + s*x, 0,
    t*x*z + s*y, t*y*z - s*x, t*z*z + c,   0,
    0, 0, 0, 1 };
  mult_cur (m);
}

void
glOrthof (GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f)
{
  GLfloat m[16] = {
    2/(r-l), 0, 0, 0,
    0, 2/(t-b), 0, 0,
    0, 0, -2/(f-n), 0,
    -(r+l)/(r-l), -(t+b)/(t-b), -(f+n)/(f-n), 1 };
  mult_cur (m);
}

void
glFrustumf (GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f)
{
  GLfloat m[16] = {
    2*n/(r-l), 0, 0, 0,
    0, 2*n/(t-b), 0, 0,
    (r+l)/(r-l), (t+b)/(t-b), -(f+n)/(f-n), -1,
    0, 0, -2*f*n/(f-n), 0 };
  mult_cur (m);
}


/***************************************************************************
  Current values and client arrays
 */

void glColor4f (GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
  ff_init();
  S.cm_seq = (S.cm_seq == 1) ? 2 : 0;   /* see jwzgles_material_quirk() */
  S.color[0] = r; S.color[1] = g; S.color[2] = b; S.color[3] = a;
}

void glColor4ub (GLubyte r, GLubyte g, GLubyte b, GLubyte a)
{ glColor4f (r/255.0f, g/255.0f, b/255.0f, a/255.0f); }

void glNormal3f (GLfloat x, GLfloat y, GLfloat z)
{ ff_init(); S.normal[0] = x; S.normal[1] = y; S.normal[2] = z; }

void
glMultiTexCoord4f (GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q)
{
  ff_init();
  int u = target - GL_TEXTURE0;
  if (u < 0 || u >= MAX_UNITS) return;
  S.texcoord[u][0] = s; S.texcoord[u][1] = t;
  S.texcoord[u][2] = r; S.texcoord[u][3] = q;
}

static void
set_pointer (client_array *a, GLint size, GLenum type, GLsizei stride,
             const void *ptr)
{
  ff_init();
  a->size = size; a->type = type; a->stride = stride; a->ptr = ptr;
  a->buffer = S.array_buffer;
}

void glVertexPointer (GLint size, GLenum type, GLsizei stride, const void *p)
{ set_pointer (&S.vertex, size, type, stride, p); }
void glColorPointer (GLint size, GLenum type, GLsizei stride, const void *p)
{ set_pointer (&S.color_a, size, type, stride, p); }
void glNormalPointer (GLenum type, GLsizei stride, const void *p)
{ set_pointer (&S.normal_a, 3, type, stride, p); }
void glTexCoordPointer (GLint size, GLenum type, GLsizei stride, const void *p)
{ set_pointer (&S.texc[S.client_active], size, type, stride, p); }

void
glGetPointerv (GLenum pname, void **params)
{
  ff_init();
  switch (pname) {
  case 0x808E: *params = (void *) S.vertex.ptr; break;   /* VERTEX_ARRAY_POINTER */
  case 0x808F: *params = (void *) S.normal_a.ptr; break;
  case 0x8090: *params = (void *) S.color_a.ptr; break;
  case 0x8092: *params = (void *) S.texc[S.client_active].ptr; break;
  default: *params = 0; break;
  }
}

static client_array *
array_for (GLenum cap)
{
  ff_init();
  switch (cap) {
  case GL_VERTEX_ARRAY:        return &S.vertex;
  case GL_COLOR_ARRAY:         return &S.color_a;
  case GL_NORMAL_ARRAY:        return &S.normal_a;
  case GL_TEXTURE_COORD_ARRAY: return &S.texc[S.client_active];
  default: return NULL;
  }
}

void glEnableClientState (GLenum cap)
{ client_array *a = array_for (cap); if (a) a->enabled = GL_TRUE; }
void glDisableClientState (GLenum cap)
{ client_array *a = array_for (cap); if (a) a->enabled = GL_FALSE; }

void
glClientActiveTexture (GLenum t)
{
  ff_init();
  int u = t - GL_TEXTURE0;
  if (u >= 0 && u < MAX_UNITS) S.client_active = u;
}


/***************************************************************************
  Lighting, materials, fog, misc fixed-function state
 */

static void
copy4 (GLfloat *d, const GLfloat *s) { memcpy (d, s, 4 * sizeof(GLfloat)); }

/* Transform a point or direction by the current modelview matrix. */
static void
xform_mv (GLfloat *out, const GLfloat *in, int w)
{
  const GLfloat *m = S.mv[S.mv_depth].m;
  GLfloat x = in[0], y = in[1], z = in[2], ww = w ? in[3] : 0;
  for (int r = 0; r < 4; r++)
    out[r] = m[r]*x + m[4+r]*y + m[8+r]*z + m[12+r]*ww;
  if (!w) out[3] = 0;
}

void
glLightfv (GLenum which, GLenum pname, const GLfloat *p)
{
  ff_init();
  int i = which - GL_LIGHT0;
  if (i < 0 || i >= MAX_LIGHTS) return;
  light *l = &S.lights[i];
  switch (pname) {
  case GL_AMBIENT:  copy4 (l->ambient, p); break;
  case GL_DIFFUSE:  copy4 (l->diffuse, p); break;
  case GL_SPECULAR: copy4 (l->specular, p); break;
  case GL_POSITION: xform_mv (l->position, p, 1);
                    l->position[3] = p[3]; break;
  case GL_SPOT_DIRECTION: {
    GLfloat in[4] = { p[0], p[1], p[2], 0 }, out[4];
    xform_mv (out, in, 0);
    l->spot_dir[0] = out[0]; l->spot_dir[1] = out[1]; l->spot_dir[2] = out[2];
    break;
  }
  case GL_SPOT_EXPONENT:         l->spot_exp = p[0]; break;
  case GL_SPOT_CUTOFF:           l->spot_cutoff = p[0]; break;
  case GL_CONSTANT_ATTENUATION:  l->atten[0] = p[0]; break;
  case GL_LINEAR_ATTENUATION:    l->atten[1] = p[0]; break;
  case GL_QUADRATIC_ATTENUATION: l->atten[2] = p[0]; break;
  default: ff_warn_once ("glLight pname"); return;
  }
  S.gen++;
}

void glLightf (GLenum l, GLenum pname, GLfloat v)
{ GLfloat p[4] = { v, 0, 0, 0 }; glLightfv (l, pname, p); }

void
glLightModelfv (GLenum pname, const GLfloat *p)
{
  ff_init();
  switch (pname) {
  case GL_LIGHT_MODEL_AMBIENT:  copy4 (S.model_ambient, p); break;
  case GL_LIGHT_MODEL_TWO_SIDE: S.two_side = p[0] != 0; break;
  case GL_LIGHT_MODEL_LOCAL_VIEWER:
  case GL_LIGHT_MODEL_COLOR_CONTROL:
    break;  /* Not in GLES 1; infinite viewer, single color. */
  default: ff_warn_once ("glLightModel pname"); return;
  }
  S.gen++;
}

void glLightModelf (GLenum pname, GLfloat v)
{ GLfloat p[4] = { v, 0, 0, 0 }; glLightModelfv (pname, p); }

/* Which material colors follow the current color under
   GL_COLOR_MATERIAL.  jwzgles drops glColorMaterial (src/jwzgles-fixes.c
   routes it here), so endgame's (GL_FRONT, GL_DIFFUSE) pieces had their
   ambient tracking the color too, and came out too light. */
void
glColorMaterial (GLenum face, GLenum mode)
{
  ff_init();
  S.cm_face = face;
  S.cm_mode = mode;
  S.gen++;
}

/* Nonzero while jwzgles_glEnd() or a display list runs (counted by
   src/jwzgles-fixes.c): see WRAP(glEnable). */
int gles1_in_jwzgles_end;

/* jwzgles_glMaterialfv(), outside glBegin, turns a front ambient or
   diffuse material into glEnable (GL_COLOR_MATERIAL) + glColor4f (that
   color) before passing the call on, so that the color reaches display
   lists that carry vertex colors.  With GL_COLOR_MATERIAL on, ambient and
   diffuse then both follow the last such color, and lament, kallisti, ...
   (separate GL_AMBIENT and GL_DIFFUSE) came out much too bright.
   src/jwzgles-fixes.c sends immediate-mode glMaterial straight here, but
   a glMaterial recorded in a display list is replayed by jwzgles itself,
   side effect and all.  We implement glMaterial for real, so spot that
   exact call sequence here and undo its effect: the material stands, the
   current color goes back, and GL_COLOR_MATERIAL counts only for draws
   with a color array (the per-vertex colors jwzgles makes from glMaterial
   inside glBegin). */
static void
jwzgles_material_quirk (GLenum face, GLenum pname, const GLfloat *p)
{
  int seq = S.cm_seq;
  S.cm_seq = 0;
  if (seq != 2 || face != GL_FRONT_AND_BACK ||
      !(pname == GL_AMBIENT || pname == GL_DIFFUSE ||
        pname == GL_AMBIENT_AND_DIFFUSE) ||
      memcmp (S.color, p, sizeof (S.color)))
    return;
  S.cm_auto = GL_TRUE;
  copy4 (S.color, S.cm_prev_color);
  S.gen++;
}

void
glMaterialfv (GLenum face, GLenum pname, const GLfloat *p)
{
  ff_init();
  jwzgles_material_quirk (face, pname, p);
  for (int f = 0; f < 2; f++) {
    if (f == 0 && face == GL_BACK) continue;
    if (f == 1 && face == GL_FRONT) continue;
    material *m = &S.mat[f];
    switch (pname) {
    case GL_AMBIENT:  copy4 (m->ambient, p); break;
    case GL_DIFFUSE:  copy4 (m->diffuse, p); break;
    case GL_SPECULAR: copy4 (m->specular, p); break;
    case GL_EMISSION: copy4 (m->emission, p); break;
    case GL_SHININESS: m->shininess = p[0]; break;
    case GL_AMBIENT_AND_DIFFUSE:
      copy4 (m->ambient, p); copy4 (m->diffuse, p); break;
    default: ff_warn_once ("glMaterial pname"); return;
    }
  }
  S.gen++;
}

void glMaterialf (GLenum face, GLenum pname, GLfloat v)
{ GLfloat p[4] = { v, 0, 0, 0 }; glMaterialfv (face, pname, p); }

void glShadeModel (GLenum m) { ff_init(); S.shade_model = m; }

void
glFogfv (GLenum pname, const GLfloat *p)
{
  ff_init();
  switch (pname) {
  case GL_FOG_MODE:    S.fog_mode = (GLenum) p[0]; break;
  case GL_FOG_DENSITY: S.fog_density = p[0]; break;
  case GL_FOG_START:   S.fog_start = p[0]; break;
  case GL_FOG_END:     S.fog_end = p[0]; break;
  case GL_FOG_COLOR:   copy4 (S.fog_color, p); break;
  default: ff_warn_once ("glFog pname"); return;
  }
  S.gen++;
}

void glFogf (GLenum pname, GLfloat v)
{ GLfloat p[4] = { v, 0, 0, 0 }; glFogfv (pname, p); }

void
glAlphaFunc (GLenum func, GLfloat ref)
{
  ff_init();
  S.alpha_func = func;
  S.alpha_ref = ref < 0 ? 0 : ref > 1 ? 1 : ref;
  S.gen++;
}

static int eye_plane (const GLfloat *eq, GLfloat *out);

void
glClipPlanef (GLenum plane, const GLfloat *eq)
{
  ff_init();
  int i = plane - GL_CLIP_PLANE0;
  if (i < 0 || i >= MAX_CLIP) return;
  if (eye_plane (eq, S.clip_eq[i])) S.gen++;
}

/* A plane given in object coordinates, in eye coordinates: eq times the
   inverse of the modelview (clip planes, GL_EYE_PLANE).  0 if the
   modelview is singular. */
static int
eye_plane (const GLfloat *eq, GLfloat *out)
{
  /* Plane goes to eye space: eq * inverse(modelview).  Solve by
     transforming with the inverse transpose; for the rigid transforms
     hacks use, the inverse of the upper 3x3 is its transpose, so the
     general solution below is fine. */
  const GLfloat *m = S.mv[S.mv_depth].m;
  /* Invert the 4x4 matrix (general). */
  GLfloat inv[16], det;
  inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
  inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
  inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
  inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
  inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
  inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
  inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
  inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
  inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
  inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
  inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
  inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
  inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
  inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
  inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
  inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
  det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
  if (det == 0) return 0;
  for (int k = 0; k < 16; k++) inv[k] /= det;
  /* eq_eye = eq * inv  (row vector times matrix) */
  for (int c = 0; c < 4; c++)
    out[c] = eq[0]*inv[c*4+0] + eq[1]*inv[c*4+1] +
             eq[2]*inv[c*4+2] + eq[3]*inv[c*4+3];
  return 1;
}

/* Texture coordinate generation (glTexGen), which GLES 1 dropped:
   GL_OBJECT_LINEAR, GL_EYE_LINEAR and GL_SPHERE_MAP for s and t, done in
   the vertex shader (see build_program).  jwzgles.c only does
   GL_OBJECT_LINEAR, on the CPU, and hacks skip their sphere-mapped
   chrome under HAVE_JWZGLES; src/jwzgles-fixes.c routes jwzgles' glTexGen
   and GL_TEXTURE_GEN_* here, and hackfix/texgen.h lets blocktube and
   flyingtoasters take their desktop paths.  r and q are ignored. */
void
glTexGenfv (GLenum coord, GLenum pname, const GLfloat *p)
{
  ff_init();
  int c = coord - GL_S;
  if (c < 0 || c > 1) return;
  tex_unit *u = &S.units[S.active];
  switch (pname) {
  case GL_TEXTURE_GEN_MODE: u->gen_mode[c] = (GLenum) p[0]; break;
  case GL_OBJECT_PLANE: memcpy (u->gen_obj[c], p, 4 * sizeof(*p)); break;
  case GL_EYE_PLANE:    eye_plane (p, u->gen_eye[c]); break;
  default: return;
  }
  S.gen++;
}

void
glTexGeni (GLenum coord, GLenum pname, GLint v)
{
  GLfloat f = v;
  glTexGenfv (coord, pname, &f);
}

void glPointSize (GLfloat s) { ff_init(); S.point_size = s; S.gen++; }

void
glTexEnvfv (GLenum target, GLenum pname, const GLfloat *p)
{
  ff_init();
  tex_unit *u = &S.units[S.active];
  if (target == GL_POINT_SPRITE_OES) return;
  if (pname == GL_TEXTURE_ENV_MODE) {
    u->env_mode = (GLenum) p[0];
    if (u->env_mode == GL_COMBINE) ff_warn_once ("GL_COMBINE tex env");
  } else if (pname == GL_TEXTURE_ENV_COLOR) {
    copy4 (u->env_color, p);
  } else {
    ff_warn_once ("glTexEnv pname");
  }
  S.gen++;
}

void glTexEnvf (GLenum t, GLenum pname, GLfloat v)
{ GLfloat p[4] = { v, 0, 0, 0 }; glTexEnvfv (t, pname, p); }
void glTexEnvi (GLenum t, GLenum pname, GLint v)
{ glTexEnvf (t, pname, (GLfloat) v); }
void glTexEnviv (GLenum t, GLenum pname, const GLint *v)
{
  GLfloat p[4] = { v[0], 0, 0, 0 };
  if (pname == GL_TEXTURE_ENV_COLOR)
    for (int i = 0; i < 4; i++) p[i] = v[i] / 2147483647.0f;
  glTexEnvfv (t, pname, p);
}

/* WebGL has no logic ops: the fragment shader does them, on a copy of
   the framebuffer (see setup_logic_op).  jwxyz-gl.c uses them for GC
   functions (GXxor, ...); quasicrystal for its contrast pass. */
void glLogicOp (GLenum op) { ff_init(); S.logic_op = op; }

void glColor4x (GLfixed r, GLfixed g, GLfixed b, GLfixed a)
{ glColor4f (r/65536.0f, g/65536.0f, b/65536.0f, a/65536.0f); }


/***************************************************************************
  Enable/disable and queries
 */

static GLboolean *
ff_cap (GLenum cap)
{
  ff_init();
  if (cap >= GL_LIGHT0 && cap < GL_LIGHT0 + MAX_LIGHTS)
    return &S.light_on[cap - GL_LIGHT0];
  if (cap >= GL_CLIP_PLANE0 && cap < GL_CLIP_PLANE0 + MAX_CLIP)
    return &S.clip_on[cap - GL_CLIP_PLANE0];
  switch (cap) {
  case GL_LIGHTING:       return &S.lighting;
  case GL_COLOR_MATERIAL: return &S.color_material;
  case GL_NORMALIZE:
  case GL_RESCALE_NORMAL: return &S.normalize;
  case GL_FOG:            return &S.fog;
  case GL_ALPHA_TEST:     return &S.alpha_test;
  /* jwzgles.c implements 1D textures as 2D ones (it binds and uploads
     them as GL_TEXTURE_2D) but passes glEnable/glDisable(GL_TEXTURE_1D)
     through; so must we, or glDisable(GL_TEXTURE_1D) leaves texturing on
     (quasicrystal). */
  case GL_TEXTURE_1D:
  case GL_TEXTURE_2D:     return &S.units[S.active].tex2d;
  case GL_TEXTURE_GEN_S:  return &S.units[S.active].gen_on[0];
  case GL_TEXTURE_GEN_T:  return &S.units[S.active].gen_on[1];
  case GL_COLOR_LOGIC_OP: return &S.logic_on;
  case GL_LINE_SMOOTH:    return &S.line_smooth;
  default: return NULL;
  }
}

/* Capabilities WebGL rejects and we ignore. */
static int
ignored_cap (GLenum cap)
{
  switch (cap) {
  case GL_POINT_SMOOTH: case GL_POLYGON_SMOOTH:
  case GL_MULTISAMPLE: case GL_SAMPLE_ALPHA_TO_ONE:
  case GL_POINT_SPRITE_OES: case GL_LINE_STIPPLE: case GL_POLYGON_STIPPLE:
  case GL_AUTO_NORMAL:
  case GL_TEXTURE_GEN_R: case GL_TEXTURE_GEN_Q:
    return 1;
  default:
    return 0;
  }
}

/* jwxyz-gl.c re-sets GC state (blend, texture unit, ...) for every Xlib
   call, even when nothing changed.  Each of those is a call out to
   JavaScript and WebGL, so remember the real WebGL enables and skip the
   redundant ones.  0 = unknown, 1 = off, 2 = on. */
static struct { GLenum cap; char state; } real_caps[16];

static char *
real_cap_state (GLenum cap)
{
  for (int i = 0; i < 16; i++) {
    if (real_caps[i].cap == cap) return &real_caps[i].state;
    if (!real_caps[i].cap) { real_caps[i].cap = cap; return &real_caps[i].state; }
  }
  return NULL;
}

void
WRAP(glEnable) (GLenum cap)
{
  if (cap == GL_COLOR_MATERIAL) {     /* see jwzgles_material_quirk() */
    ff_init();
    /* jwzgles_glEnd() puts GL_COLOR_MATERIAL back as it found it, with
       a glEnable when it was on: that must not make it real.
       (gles1_in_jwzgles_end: set by src/jwzgles-fixes.c around
       jwzgles_glEnd and jwzgles_glCallList.) */
    if (S.color_material && S.cm_auto && gles1_in_jwzgles_end) return;
    if (!S.color_material || S.cm_auto) {
      S.cm_seq = 1;
      copy4 (S.cm_prev_color, S.color);
    }
    S.cm_auto = GL_FALSE;
    S.gen++;
  }
  GLboolean *b = ff_cap (cap);
  if (b) { if (!*b) { *b = GL_TRUE; S.gen++; } return; }
  if (ignored_cap (cap)) return;
  char *st = real_cap_state (cap);
  if (st && *st == 2) return;
  if (st) *st = 2;
  REAL(glEnable) (cap);
}

void
WRAP(glDisable) (GLenum cap)
{
  if (cap == GL_COLOR_MATERIAL) S.cm_auto = GL_FALSE;
  GLboolean *b = ff_cap (cap);
  if (b) { if (*b) { *b = GL_FALSE; S.gen++; } return; }
  if (ignored_cap (cap)) return;
  char *st = real_cap_state (cap);
  if (st && *st == 1) return;
  if (st) *st = 1;
  REAL(glDisable) (cap);
}

GLboolean
WRAP(glIsEnabled) (GLenum cap)
{
  GLboolean *b = ff_cap (cap);
  if (b) return *b;
  client_array *a = array_for (cap);
  if (a) return a->enabled;
  if (ignored_cap (cap)) return GL_FALSE;
  return REAL(glIsEnabled) (cap);
}

static int
ff_getf (GLenum pname, GLfloat *v)
{
  ff_init();
  switch (pname) {
  case GL_MODELVIEW_MATRIX:  memcpy (v, S.mv[S.mv_depth].m, 64); return 1;
  case GL_PROJECTION_MATRIX: memcpy (v, S.proj[S.proj_depth].m, 64); return 1;
  case GL_TEXTURE_MATRIX: {
    tex_unit *u = &S.units[S.active];
    memcpy (v, u->stack[u->depth].m, 64); return 1;
  }
  case GL_CURRENT_COLOR:  copy4 (v, S.color); return 1;
  case GL_CURRENT_NORMAL: memcpy (v, S.normal, 12); return 1;
  case GL_POINT_SIZE:     v[0] = S.point_size; return 1;
  case GL_FOG_COLOR:      copy4 (v, S.fog_color); return 1;
  case GL_FOG_DENSITY:    v[0] = S.fog_density; return 1;
  case GL_FOG_START:      v[0] = S.fog_start; return 1;
  case GL_FOG_END:        v[0] = S.fog_end; return 1;
  case GL_FOG_MODE:       v[0] = S.fog_mode; return 1;
  case GL_LIGHT_MODEL_AMBIENT: copy4 (v, S.model_ambient); return 1;
  case GL_MATRIX_MODE:    v[0] = S.matrix_mode; return 1;
  case GL_SHADE_MODEL:    v[0] = S.shade_model; return 1;
  case 0x0BF0:            v[0] = S.logic_op; return 1;  /* LOGIC_OP_MODE */
  case GL_MAX_LIGHTS:     v[0] = MAX_LIGHTS; return 1;
  case GL_MAX_CLIP_PLANES: v[0] = MAX_CLIP; return 1;
  case GL_MAX_TEXTURE_UNITS: v[0] = MAX_UNITS; return 1;
  case GL_MAX_MODELVIEW_STACK_DEPTH:  v[0] = MV_DEPTH; return 1;
  case GL_MAX_PROJECTION_STACK_DEPTH: v[0] = PROJ_DEPTH; return 1;
  case GL_MAX_TEXTURE_STACK_DEPTH:    v[0] = TEX_DEPTH; return 1;
  case GL_CLIENT_ACTIVE_TEXTURE: v[0] = GL_TEXTURE0 + S.client_active; return 1;

  /* Client array state, which jwzgles saves and restores around its
     display list replays. */
  case 0x807A: v[0] = S.vertex.size; return 1;        /* VERTEX_ARRAY_SIZE */
  case 0x807B: v[0] = S.vertex.type; return 1;
  case 0x807C: v[0] = S.vertex.stride; return 1;
  case 0x807E: v[0] = S.normal_a.type; return 1;      /* NORMAL_ARRAY_TYPE */
  case 0x807F: v[0] = S.normal_a.stride; return 1;
  case 0x8081: v[0] = S.color_a.size; return 1;       /* COLOR_ARRAY_SIZE */
  case 0x8082: v[0] = S.color_a.type; return 1;
  case 0x8083: v[0] = S.color_a.stride; return 1;
  case 0x8088: v[0] = S.texc[S.client_active].size; return 1;
  case 0x8089: v[0] = S.texc[S.client_active].type; return 1;
  case 0x808A: v[0] = S.texc[S.client_active].stride; return 1;
  case 0x8896: v[0] = S.vertex.buffer; return 1;      /* *_BUFFER_BINDING */
  case 0x8897: v[0] = S.normal_a.buffer; return 1;
  case 0x8898: v[0] = S.color_a.buffer; return 1;
  case 0x889A: v[0] = S.texc[S.client_active].buffer; return 1;
  case GL_ARRAY_BUFFER_BINDING: v[0] = S.array_buffer; return 1;
  case GL_ELEMENT_ARRAY_BUFFER_BINDING: v[0] = S.element_buffer; return 1;
  default: return 0;
  }
}

/* Desktop/GLES 1 names WebGL spells differently. */
static GLenum
webgl_pname (GLenum pname)
{
  switch (pname) {
  case 0x0BE0: return 0x80C8;   /* GL_BLEND_DST -> GL_BLEND_DST_RGB */
  case 0x0BE1: return 0x80C9;   /* GL_BLEND_SRC -> GL_BLEND_SRC_RGB */
  default: return pname;
  }
}

void
WRAP(glGetFloatv) (GLenum pname, GLfloat *v)
{
  if (!ff_getf (pname, v)) REAL(glGetFloatv) (webgl_pname (pname), v);
}

void
WRAP(glGetIntegerv) (GLenum pname, GLint *v)
{
  GLfloat f[16];
  if (pname == GL_ACTIVE_TEXTURE) { v[0] = active_wanted; return; }
  /* After a fixed-function draw WebGL may still have our program bound. */
  if (pname == GL_CURRENT_PROGRAM) { v[0] = S.user_program; return; }
  if (pname == GL_VERTEX_ARRAY_BINDING) { v[0] = S.user_vao; return; }
  if (pname == GL_TEXTURE_BINDING_2D &&
      active_wanted == GL_TEXTURE0 + S.active) {
    /* WebGL would name our stand-in for texture 0. */
    v[0] = S.units[S.active].bound;
    return;
  }
  if (pname == GL_TEXTURE_BINDING_2D) sync_active();
  if (ff_getf (pname, f)) {
    int n = (pname == GL_MODELVIEW_MATRIX || pname == GL_PROJECTION_MATRIX ||
             pname == GL_TEXTURE_MATRIX) ? 16 :
            (pname == GL_CURRENT_COLOR || pname == GL_FOG_COLOR ||
             pname == GL_LIGHT_MODEL_AMBIENT) ? 4 :
            pname == GL_CURRENT_NORMAL ? 3 : 1;
    for (int i = 0; i < n; i++) v[i] = (GLint) f[i];
    return;
  }
  REAL(glGetIntegerv) (webgl_pname (pname), v);
}

void
WRAP(glGetBooleanv) (GLenum pname, GLboolean *v)
{
  GLfloat f[16];
  if (ff_getf (pname, f)) { v[0] = f[0] != 0; return; }
  REAL(glGetBooleanv) (webgl_pname (pname), v);
}

const GLubyte *
WRAP(glGetString) (GLenum name)
{
  if (name == GL_EXTENSIONS) {
    ff_init();
    if (!S.extensions) {
      /* What jwxyz-gl.c and jwzgles.c look for, in GLES 1 terms. */
      const char *base = (const char *) REAL(glGetString) (GL_EXTENSIONS);
      const char *ours = "GL_OES_texture_npot GL_OES_framebuffer_object "
                         "GL_OES_matrix_get GL_OES_point_size_array ";
      size_t L = strlen (ours) + (base ? strlen (base) : 0) + 1;
      S.extensions = malloc (L);
      strcpy (S.extensions, ours);
      if (base) strcat (S.extensions, base);
    }
    return (const GLubyte *) S.extensions;
  }
  /* Report what the context really is: GLES 3.0, with GLSL ES 3.00.
     glsl-utils.c parses this ("OpenGL ES %d.%d") to pick the shaders'
     #version; the GLES 1.1 API is there too, through this file. */
  if (name == GL_VERSION)
    return (const GLubyte *)
      "OpenGL ES 3.0 (WebGL 2.0; GLES 1.1 by wasmscreensaver)";
  return REAL(glGetString) (name);
}

void
WRAP(glHint) (GLenum target, GLenum mode)
{
  switch (target) {
  case GL_PERSPECTIVE_CORRECTION_HINT: case GL_POINT_SMOOTH_HINT:
  case GL_LINE_SMOOTH_HINT: case GL_POLYGON_SMOOTH_HINT: case GL_FOG_HINT:
  case GL_GENERATE_MIPMAP_HINT:
    return;
  default:
    REAL(glHint) (target, mode);
  }
}

void
WRAP(glLineWidth) (GLfloat w)
{
  /* Browsers only draw 1-pixel lines; wider ones are drawn as quads by
     draw_wide_lines. */
  ff_init();
  S.line_width = w;
  REAL(glLineWidth) (w);
}

void
WRAP(glPixelStorei) (GLenum pname, GLint param)
{
  /* GL_PACK_ROW_LENGTH etc. are fine in WebGL 2; nothing to adapt. */
  REAL(glPixelStorei) (pname, param);
}


/***************************************************************************
  Textures: track formats (for texture environments) and GL_GENERATE_MIPMAP
 */

static tex_info *
tex_find (GLuint id, int create)
{
  for (int i = 0; i < S.ntextures; i++)
    if (S.textures[i].id == id) return &S.textures[i];
  if (!create) return NULL;
  if (S.ntextures >= S.textures_size) {
    S.textures_size = S.textures_size ? S.textures_size * 2 : 64;
    S.textures = realloc (S.textures, S.textures_size * sizeof(*S.textures));
  }
  tex_info *t = &S.textures[S.ntextures++];
  t->id = id; t->format = GL_RGBA;
  t->gen_mipmap = t->has_image = t->own_levels = t->mips_stale = GL_FALSE;
  t->mip_filter = GL_TRUE;   /* GL_NEAREST_MIPMAP_LINEAR */
  t->lod_bias = 0;
  return t;
}

/* GL and GLES 1 have a default texture object, named 0, on every unit:
   many hacks (atlantis, stairs, ...) call glTexImage2D without ever
   calling glGenTextures/glBindTexture.  WebGL has no such object; binding
   0 binds nothing, and texImage2D/texParameter then fail with "no texture
   bound to target".  Stand in for it with a hidden texture per unit,
   bound whenever the app has 0 bound.  default_live[u] says WebGL really
   has default_tex[u] bound on unit u (it starts out with nothing). */
static GLuint default_tex[MAX_UNITS];
static GLboolean default_live[MAX_UNITS];

/* Bind unit S.active's default texture; the active unit must be synced. */
static void
bind_default_tex (void)
{
  int u = S.active;
  if (!default_tex[u]) glGenTextures (1, &default_tex[u]);
  REAL(glBindTexture) (GL_TEXTURE_2D, default_tex[u]);
  default_live[u] = GL_TRUE;
}

/* Before a call that acts on the bound GL_TEXTURE_2D: make sure texture 0
   means the default texture.  Also syncs the active unit. */
static void
tex_target_ready (GLenum target)
{
  sync_active();
  if (target == GL_TEXTURE_2D && active_wanted == GL_TEXTURE0 + S.active &&
      S.units[S.active].bound == 0 && !default_live[S.active])
    bind_default_tex();
}

void
WRAP(glActiveTexture) (GLenum t)
{
  ff_init();
  int u = t - GL_TEXTURE0;
  if (u >= 0 && u < MAX_UNITS) S.active = u;
  active_wanted = t;
}

void
WRAP(glBindTexture) (GLenum target, GLuint id)
{
  ff_init();
  sync_active();
  if (target == GL_TEXTURE_2D && active_wanted == GL_TEXTURE0 + S.active) {
    S.units[S.active].bound = id;
    if (id == 0) { bind_default_tex(); return; }
    default_live[S.active] = GL_FALSE;
  }
  REAL(glBindTexture) (target, id);
}

void
WRAP(glDeleteTextures) (GLsizei n, const GLuint *ids)
{
  ff_init();
  for (int i = 0; i < n; i++) {
    for (int k = 0; k < S.ntextures; k++)
      if (S.textures[k].id == ids[i]) {
        S.textures[k] = S.textures[--S.ntextures];
        break;
      }
  }
  REAL(glDeleteTextures) (n, ids);
  /* Units that had a deleted texture bound revert to texture 0, which in
     WebGL is "nothing": put the default texture back there. */
  for (int u = 0; u < MAX_UNITS; u++) {
    GLuint b = S.units[u].bound;
    if (!b) continue;
    for (int i = 0; i < n; i++)
      if (ids[i] == b) {
        S.units[u].bound = 0;
        default_live[u] = GL_FALSE;
        if (default_tex[u]) {
          REAL(glActiveTexture) (GL_TEXTURE0 + u);
          REAL(glBindTexture) (GL_TEXTURE_2D, default_tex[u]);
          default_live[u] = GL_TRUE;
          REAL(glActiveTexture) (active_real);
        }
        break;
      }
  }
}

static GLenum
base_format (GLint internal)
{
  switch (internal) {
  case GL_ALPHA: case GL_LUMINANCE: case GL_LUMINANCE_ALPHA:
  case GL_RGB: case GL_RGBA:
    return internal;
  case 1: return GL_LUMINANCE;
  case 2: return GL_LUMINANCE_ALPHA;
  case 3: case GL_RGB8: return GL_RGB;
  case 4: case GL_RGBA8: case GL_BGRA_EXT: return GL_RGBA;
  case GL_INTENSITY: return GL_LUMINANCE;
  default: return GL_RGBA;
  }
}

/* Mipmaps.  Hacks build them with gluBuild2DMipmaps, which jwzgles.c
   reduces to level 0 only, also turning mipmapped minification filters
   into plain ones ("We don't *really* implement mipmaps"; undone by
   src/jwzgles-fixes.c).  Minified textures then sparkle instead of
   averaging as on desktop (gibson's towers, texfont text, ...).  So a
   texture whose minification filter wants mipmaps (GL's default filter
   does: gibson never sets one) gets them generated from level 0, unless
   the app supplies its own levels: lazily, before a fixed-function draw
   samples it (build_stale_mipmaps), so that textures only GLSL hacks or
   framebuffers use are left alone.  GL_GENERATE_MIPMAP builds them at
   once, as GLES 1 does. */
static void
maybe_mipmap (GLenum target, GLint level)
{
  if (target != GL_TEXTURE_2D) return;
  tex_info *t = tex_find (S.units[S.active].bound, level != 0);
  if (!t) return;
  if (level != 0) { t->own_levels = GL_TRUE; return; }
  t->mips_stale = GL_TRUE;
  if (t->gen_mipmap) {
    glGenerateMipmap (GL_TEXTURE_2D);
    t->mips_stale = GL_FALSE;
  }
}

/* Before a fixed-function draw: build the mipmaps that the enabled units'
   textures need (see maybe_mipmap). */
static void
build_stale_mipmaps (uint64_t k)   /* an ff_key */
{
  for (int u = 0; u < MAX_UNITS; u++) {
    if (!((k >> (32 + 8*u)) & 1)) continue;
    tex_info *t = tex_find (S.units[u].bound, 0);
    if (!t || !t->mips_stale || !t->mip_filter || t->own_levels ||
        !t->has_image)
      continue;
    REAL(glActiveTexture) (GL_TEXTURE0 + u);
    glGenerateMipmap (GL_TEXTURE_2D);
    REAL(glActiveTexture) (active_real);
    t->mips_stale = GL_FALSE;
  }
}

void
WRAP(glTexImage2D) (GLenum target, GLint level, GLint internal,
                    GLsizei w, GLsizei h, GLint border,
                    GLenum format, GLenum type, const void *data)
{
  ff_init();
  tex_target_ready (target);
  /* Desktop-style internal formats (1..4, GL_RGB8, ...) become the
     unsized GLES formats WebGL accepts with unsized external formats. */
  GLenum base = base_format (internal);
  if (format == GL_BGRA_EXT) {
    ff_warn_once ("BGRA textures");
    format = GL_RGBA;
  }
  if (target == GL_TEXTURE_2D && level == 0) {
    tex_info *t = tex_find (S.units[S.active].bound, 1);
    t->format = base;
    t->has_image = w > 0 && h > 0;
  }
  /* Byte data in a GLES 1 format gets the matching unsized internal
     format; anything else (GL_R8 with GL_RED from GLSL hacks, float
     formats, ...) is already a valid WebGL 2 combination. */
  GLint ifmt = internal;
  if (type == GL_UNSIGNED_BYTE &&
      (format == GL_ALPHA || format == GL_LUMINANCE ||
       format == GL_LUMINANCE_ALPHA || format == GL_RGB || format == GL_RGBA))
    ifmt = format;
  if (ifmt == GL_INTENSITY) ifmt = GL_LUMINANCE;
  REAL(glTexImage2D) (target, level, ifmt, w, h, border, format, type, data);
  maybe_mipmap (target, level);
}

void
WRAP(glTexSubImage2D) (GLenum target, GLint level, GLint x, GLint y,
                       GLsizei w, GLsizei h, GLenum format, GLenum type,
                       const void *data)
{
  tex_target_ready (target);
  if (format == GL_BGRA_EXT) format = GL_RGBA;
  REAL(glTexSubImage2D) (target, level, x, y, w, h, format, type, data);
  maybe_mipmap (target, level);
}

/* The canvas is created with alpha: false, so the default framebuffer is
   RGB.  GLES 1 copies from it into RGBA textures with alpha = 1, but WebGL 2
   (ES 3 rules) refuses copyTex[Sub]Image when the texture has components
   the framebuffer lacks: INVALID_OPERATION (noof's screenshot texture).

   Is the read framebuffer the default one? */
static int
reading_default_fb (void)
{
  GLint fb = 0;
  REAL(glGetIntegerv) (GL_READ_FRAMEBUFFER_BINDING, &fb);
  return fb == 0;
}

static int
has_alpha (GLenum base)
{
  return base == GL_RGBA || base == GL_ALPHA || base == GL_LUMINANCE_ALPHA;
}

/* For glCopyTexSubImage2D from the default framebuffer into a texture
   with alpha: blit the region into a scratch RGBA renderbuffer first
   (blits may convert formats), and copy from there. */
static void
copy_sub_via_rgba (GLenum target, GLint level, GLint xo, GLint yo,
                   GLint x, GLint y, GLsizei w, GLsizei h)
{
  static GLuint fbo, rb;
  static GLsizei rb_w, rb_h;
  GLint draw_fb = 0;
  REAL(glGetIntegerv) (GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
  if (!fbo) {
    glGenFramebuffers (1, &fbo);
    glGenRenderbuffers (1, &rb);
  }
  if (w > rb_w || h > rb_h) {
    rb_w = w > rb_w ? w : rb_w;
    rb_h = h > rb_h ? h : rb_h;
    glBindRenderbuffer (GL_RENDERBUFFER, rb);
    glRenderbufferStorage (GL_RENDERBUFFER, GL_RGBA8, rb_w, rb_h);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer (GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_RENDERBUFFER, rb);
  }
  glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fbo);
  /* Blits are scissored; copies are not. */
  GLboolean scissor = REAL(glIsEnabled) (GL_SCISSOR_TEST);
  if (scissor) REAL(glDisable) (GL_SCISSOR_TEST);
  glBlitFramebuffer (x, y, x + w, y + h, 0, 0, w, h,
                     GL_COLOR_BUFFER_BIT, GL_NEAREST);
  if (scissor) REAL(glEnable) (GL_SCISSOR_TEST);
  glBindFramebuffer (GL_READ_FRAMEBUFFER, fbo);
  REAL(glCopyTexSubImage2D) (target, level, xo, yo, 0, 0, w, h);
  glBindFramebuffer (GL_READ_FRAMEBUFFER, 0);
  glBindFramebuffer (GL_DRAW_FRAMEBUFFER, draw_fb);
}

void
WRAP(glCopyTexImage2D) (GLenum target, GLint level, GLenum internal,
                        GLint x, GLint y, GLsizei w, GLsizei h, GLint border)
{
  ff_init();
  tex_target_ready (target);
  GLenum base = base_format (internal);
  if (target == GL_TEXTURE_2D && level == 0) {
    tex_info *t = tex_find (S.units[S.active].bound, 1);
    t->format = base;
    t->has_image = w > 0 && h > 0;
  }
  /* From the RGB default framebuffer, alpha would be 1 anyway. */
  GLenum copy_fmt = base;
  if (base == GL_RGBA && reading_default_fb()) copy_fmt = GL_RGB;
  REAL(glCopyTexImage2D) (target, level, copy_fmt, x, y, w, h, border);
  maybe_mipmap (target, level);
}

void
WRAP(glCopyTexSubImage2D) (GLenum target, GLint level, GLint xo, GLint yo,
                           GLint x, GLint y, GLsizei w, GLsizei h)
{
  tex_target_ready (target);
  tex_info *t = (target == GL_TEXTURE_2D)
    ? tex_find (S.units[S.active].bound, 0) : NULL;
  if (t && has_alpha (t->format) && w > 0 && h > 0 && reading_default_fb())
    copy_sub_via_rgba (target, level, xo, yo, x, y, w, h);
  else
    REAL(glCopyTexSubImage2D) (target, level, xo, yo, x, y, w, h);
  maybe_mipmap (target, level);
}

#define XSS_LIST_TEXGEN_ENABLE 0x7E70   /* shared with jwzgles-fixes.c */
#define XSS_LIST_TEXGEN_MODE   0x7E71

static int
tex_param (GLenum target, GLenum pname, GLfloat v)
{
  ff_init();
  /* glTexGen state compiled into a jwzgles display list comes back as
     glTexParameterf on these made-up targets: see src/jwzgles-fixes.c. */
  if (target == XSS_LIST_TEXGEN_ENABLE) {
    if (v) glEnable (pname); else glDisable (pname);
    return 1;
  }
  if (target == XSS_LIST_TEXGEN_MODE) {
    glTexGenfv (pname, GL_TEXTURE_GEN_MODE, &v);
    return 1;
  }
  tex_target_ready (target);
  if (pname == GL_GENERATE_MIPMAP) {
    tex_info *t = tex_find (S.units[S.active].bound, 1);
    t->gen_mipmap = v != 0;
    return 1;
  }
  /* GL_TEXTURE_LOD_BIAS (GL 1.4; WebGL has no such parameter): added to
     the level of detail in the fragment shader.  texfont sets 0.25. */
  if (pname == 0x8501 /* GL_TEXTURE_LOD_BIAS */) {
    tex_find (S.units[S.active].bound, 1)->lod_bias = v;
    return 1;
  }
  if (pname == GL_TEXTURE_MIN_FILTER && target == GL_TEXTURE_2D) {
    tex_info *t = tex_find (S.units[S.active].bound, 1);
    GLenum f = (GLenum) v;
    GLboolean mip = (f == GL_NEAREST_MIPMAP_NEAREST ||
                     f == GL_LINEAR_MIPMAP_NEAREST ||
                     f == GL_NEAREST_MIPMAP_LINEAR ||
                     f == GL_LINEAR_MIPMAP_LINEAR);
    t->mip_filter = mip;
    REAL(glTexParameteri) (target, pname, f);
    return 1;
  }
  if (pname == GL_TEXTURE_WRAP_S || pname == GL_TEXTURE_WRAP_T) {
    if ((GLenum) v == 0x2900 /* GL_CLAMP */) {
      REAL(glTexParameteri) (target, pname, GL_CLAMP_TO_EDGE);
      return 1;
    }
  }
  if (pname == 0x8066 /* GL_TEXTURE_PRIORITY: desktop only */)
    return 1;
  return 0;
}

void WRAP(glTexParameteri) (GLenum t, GLenum p, GLint v)
{ if (!tex_param (t, p, v)) REAL(glTexParameteri) (t, p, v); }
void WRAP(glTexParameterf) (GLenum t, GLenum p, GLfloat v)
{ if (!tex_param (t, p, v)) REAL(glTexParameterf) (t, p, v); }
void WRAP(glTexParameteriv) (GLenum t, GLenum p, const GLint *v)
{ if (!tex_param (t, p, v[0])) REAL(glTexParameteriv) (t, p, v); }
void WRAP(glTexParameterfv) (GLenum t, GLenum p, const GLfloat *v)
{ if (!tex_param (t, p, v[0])) REAL(glTexParameterfv) (t, p, v); }


/***************************************************************************
  Buffers and programs
 */

void
WRAP(glBindBuffer) (GLenum target, GLuint b)
{
  ff_init();
  if (target == GL_ARRAY_BUFFER) S.array_buffer = b;
  else if (target == GL_ELEMENT_ARRAY_BUFFER) {
    S.element_buffer = b;
    if (!S.user_vao) S.vao0_element_buffer = b;
  }
  REAL(glBindBuffer) (target, b);
}

/* Hacks with their own shaders (glsl-utils.c) may use their own vertex
   array objects.  Our fixed-function draws use a private VAO and put
   the app's binding back afterwards; the element buffer binding is VAO
   state, so follow it. */
void
WRAP(glBindVertexArray) (GLuint v)
{
  ff_init();
  S.user_vao = v;
  REAL(glBindVertexArray) (v);
  if (!v) {
    S.element_buffer = S.vao0_element_buffer;
  } else {
    GLint e = 0;
    REAL(glGetIntegerv) (GL_ELEMENT_ARRAY_BUFFER_BINDING, &e);
    S.element_buffer = e;
  }
}

void
WRAP(glUseProgram) (GLuint p)
{
  ff_init();
  sync_active();   /* GLSL hacks may use texture calls we don't wrap */
  S.user_program = p;
  S.current_program = p;
  REAL(glUseProgram) (p);
}

/* The canvas's framebuffer is RGB8 (alpha: false) and single-sampled.
   WebGL 2 only resolves a multisampled framebuffer into one of exactly
   the same format, so hopffibration's MSAA blit (from GL_RGBA8) into it
   fails with GL_INVALID_OPERATION.  Blits into the canvas therefore go
   through a single-sampled GL_RGBA8 renderbuffer: resolve there, then
   copy (and convert) to the canvas. */
void
WRAP(glBlitFramebuffer) (GLint sx0, GLint sy0, GLint sx1, GLint sy1,
                         GLint dx0, GLint dy0, GLint dx1, GLint dy1,
                         GLbitfield mask, GLenum filter)
{
  static GLuint fbo, rb;
  static GLint rb_w, rb_h;
  GLint draw = 0, read = 0;
  REAL(glGetIntegerv) (GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  REAL(glGetIntegerv) (GL_READ_FRAMEBUFFER_BINDING, &read);
  if (draw || !read || !(mask & GL_COLOR_BUFFER_BIT) ||
      sx0 < 0 || sy0 < 0 || sx1 < 0 || sy1 < 0) {
    REAL(glBlitFramebuffer) (sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1,
                             mask, filter);
    return;
  }
  if (mask & ~GL_COLOR_BUFFER_BIT)
    REAL(glBlitFramebuffer) (sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1,
                             mask & ~GL_COLOR_BUFFER_BIT, GL_NEAREST);

  GLint w = sx0 > sx1 ? sx0 : sx1, h = sy0 > sy1 ? sy0 : sy1;
  if (!fbo) {
    glGenFramebuffers (1, &fbo);
    glGenRenderbuffers (1, &rb);
  }
  if (w > rb_w || h > rb_h) {
    GLint old_rb = 0;
    REAL(glGetIntegerv) (GL_RENDERBUFFER_BINDING, &old_rb);
    rb_w = w > rb_w ? w : rb_w;
    rb_h = h > rb_h ? h : rb_h;
    glBindRenderbuffer (GL_RENDERBUFFER, rb);
    glRenderbufferStorage (GL_RENDERBUFFER, GL_RGBA8, rb_w, rb_h);
    glBindRenderbuffer (GL_RENDERBUFFER, old_rb);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer (GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_RENDERBUFFER, rb);
  }
  glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fbo);
  /* A multisample resolve needs identical source and target rectangles. */
  REAL(glBlitFramebuffer) (sx0, sy0, sx1, sy1, sx0, sy0, sx1, sy1,
                           GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer (GL_DRAW_FRAMEBUFFER, 0);
  glBindFramebuffer (GL_READ_FRAMEBUFFER, fbo);
  REAL(glBlitFramebuffer) (sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1,
                           GL_COLOR_BUFFER_BIT, filter);
  glBindFramebuffer (GL_READ_FRAMEBUFFER, read);
}

/* wasm-ld only resolves __real_glFoo when something names glFoo itself;
   these references (which become __wrap_glFoo) make sure of that for
   wrapped functions that few hacks call. */
__attribute__((used)) static void *const keep_real[] = {
  (void *) glBindVertexArray, (void *) glBlitFramebuffer,
};


/***************************************************************************
  Shader generation
 */

/* Everything that changes the generated code goes into the key. */
typedef uint64_t ff_key;

enum {
  K_LIGHTING   = 1u << 0,
  K_TWO_SIDE   = 1u << 1,
  K_COLORMAT   = 1u << 2,
  K_NORMALIZE  = 1u << 3,
  K_FLAT       = 1u << 4,
  K_POINTS     = 1u << 5,
  K_WIDE       = 1u << 6,   /* lines expanded to quads */
  K_SMOOTHL    = 1u << 7,   /* ... antialiased (GL_LINE_SMOOTH) */
  /* bits 8..15:  light mask */
  /* bits 16..17: fog mode (0 none, 1 linear, 2 exp, 3 exp2) */
  /* bits 18..20: alpha func (0 = no test) */
  /* bits 21..26: clip plane mask */
  /* bits 27..30: logic op & 15; bit 31: logic op on */
  /* bits 32..39: unit 0 (enabled, env mode 3 bits, format 3 bits) */
  /* bits 40..47: unit 1 */
  /* bits 48..50: color material mode (cm_code); bit 51: front, 52: back */
  /* bits 53..56: unit 0 texgen, 2 bits each for s and t (gen_code);
     bits 57..60: unit 1 */
};

/* Texgen modes: 0 off, 1 object linear, 2 eye linear, 3 sphere map. */
static int
gen_code (const tex_unit *t, int c)
{
  if (!t->gen_on[c]) return 0;
  switch (t->gen_mode[c]) {
  case GL_OBJECT_LINEAR: return 1;
  case GL_EYE_LINEAR:    return 2;
  case GL_SPHERE_MAP:    return 3;
  default:               return 0;
  }
}

/* glColorMaterial modes, 0 being GL's default. */
static int
cm_code (GLenum mode)
{
  switch (mode) {
  case GL_AMBIENT:  return 1;
  case GL_DIFFUSE:  return 2;
  case GL_SPECULAR: return 3;
  case GL_EMISSION: return 4;
  default:          return 0;   /* GL_AMBIENT_AND_DIFFUSE */
  }
}

static int
env_code (GLenum m)
{
  switch (m) {
  case GL_REPLACE: return 1; case GL_DECAL: return 2; case GL_BLEND: return 3;
  case GL_ADD: return 4; default: return 0;  /* MODULATE, COMBINE */
  }
}

static int
fmt_code (GLenum f)
{
  switch (f) {
  case GL_ALPHA: return 1; case GL_LUMINANCE: return 2;
  case GL_LUMINANCE_ALPHA: return 3; case GL_RGB: return 4; default: return 5;
  }
}

static int
afunc_code (GLenum f)
{
  return (f >= GL_NEVER && f <= GL_ALWAYS) ? (int) (f - GL_NEVER) : 7;
}

static ff_key
current_key (GLenum prim)
{
  ff_key k = 0;
  if (S.lighting) {
    k |= K_LIGHTING;
    if (S.two_side) k |= K_TWO_SIDE;
    if (S.normalize) k |= K_NORMALIZE;
    unsigned mask = 0;
    for (int i = 0; i < MAX_LIGHTS; i++) if (S.light_on[i]) mask |= 1u << i;
    k |= (ff_key) mask << 8;
  }
  if (S.color_material && (!S.cm_auto || S.color_a.enabled)) {
    k |= K_COLORMAT;
    k |= (ff_key) cm_code (S.cm_mode) << 48;
    if (S.cm_face != GL_BACK)  k |= (ff_key) 1 << 51;
    if (S.cm_face != GL_FRONT) k |= (ff_key) 1 << 52;
  }
  if (S.shade_model == GL_FLAT) k |= K_FLAT;
  if (prim == GL_POINTS) k |= K_POINTS;
  if (S.wide) k |= K_WIDE | (S.line_smooth ? K_SMOOTHL : 0);
  if (S.fog) {
    int f = S.fog_mode == GL_LINEAR ? 1 : S.fog_mode == GL_EXP2 ? 3 : 2;
    k |= (ff_key) f << 16;
  }
  if (S.alpha_test && S.alpha_func != GL_ALWAYS)
    k |= (ff_key) (afunc_code (S.alpha_func) + 1) << 18;
  unsigned cm = 0;
  for (int i = 0; i < MAX_CLIP; i++) if (S.clip_on[i]) cm |= 1u << i;
  k |= (ff_key) cm << 21;
  if (S.logic_on && S.logic_op != GL_COPY && (S.logic_op & ~15u) == 0x1500)
    k |= ((ff_key) 1 << 31) | ((ff_key) (S.logic_op & 15) << 27);
  for (int u = 0; u < MAX_UNITS; u++) {
    tex_unit *t = &S.units[u];
    if (!t->tex2d) continue;
    tex_info *ti = tex_find (t->bound, 0);
    /* Texture 0 counts once it has an image (see default_tex). */
    if (!t->bound && !(default_live[u] && ti)) continue;
    if (!ti || !ti->has_image) continue;   /* incomplete: see tex_info */
    unsigned bits = 1 | (env_code (t->env_mode) << 1) |
                    (fmt_code (ti ? ti->format : GL_RGBA) << 4);
    k |= (ff_key) bits << (32 + 8*u);
    k |= (ff_key) (gen_code (t, 0) | (gen_code (t, 1) << 2)) << (53 + 4*u);
  }
  return k;
}

struct program {
  ff_key key;
  GLuint prog;
  unsigned gen;
  GLint u_mvp, u_mv, u_nm, u_tm[MAX_UNITS], u_tex[MAX_UNITS], u_envc[MAX_UNITS];
  GLint u_tgo[MAX_UNITS], u_tge[MAX_UNITS], u_lodb[MAX_UNITS];
  GLint u_point, u_model_amb, u_mat[2][5];
  GLint u_lamb[MAX_LIGHTS], u_ldif[MAX_LIGHTS], u_lspec[MAX_LIGHTS];
  GLint u_lpos[MAX_LIGHTS], u_lspot[MAX_LIGHTS], u_latt[MAX_LIGHTS];
  GLint u_fogc, u_fogp, u_aref, u_clip[MAX_CLIP];
  GLint u_dst, u_dstorg, u_wide;
};

/* GLSL for the logic ops, GL_CLEAR (0x1500) to GL_SET (0x150F), on uvec4
   s (fragment) and d (framebuffer). */
static const char *logic_glsl[16] = {
  "uvec4(0u)", "s & d", "s & ~d", "s", "~s & d", "d", "s ^ d", "s | d",
  "~(s | d)", "~(s ^ d)", "~d", "s | ~d", "~s", "~s | d", "~(s & d)",
  "uvec4(255u)" };

/* Texture unit for the framebuffer copy: far above what hacks use. */
#define LOGIC_UNIT 15

/* Small growable string builder. */
typedef struct { char *s; size_t n, cap; } sb;
static void
sb_add (sb *b, const char *fmt, ...)
{
  va_list ap;
  for (;;) {
    va_start (ap, fmt);
    size_t room = b->cap - b->n;
    int w = vsnprintf (b->s ? b->s + b->n : NULL, b->s ? room : 0, fmt, ap);
    va_end (ap);
    if (b->s && (size_t) w < room) { b->n += w; return; }
    b->cap = (b->cap + w + 1) * 2;
    b->s = realloc (b->s, b->cap);
  }
}

static const char *afunc_glsl[8] = {
  "false", "a < r", "a == r", "a <= r", "a > r", "a != r", "a >= r", "true" };

static GLuint
compile (GLenum type, const char *src)
{
  GLuint sh = glCreateShader (type);
  glShaderSource (sh, 1, &src, NULL);
  glCompileShader (sh);
  GLint ok = 0;
  glGetShaderiv (sh, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetShaderInfoLog (sh, sizeof(log), NULL, log);
    fprintf (stderr, "gles1: shader compile failed:\n%s\n%s\n", log, src);
  }
  return sh;
}

static program *
build_program (ff_key k)
{
  int lighting = !!(k & K_LIGHTING), two = !!(k & K_TWO_SIDE);
  int colormat = !!(k & K_COLORMAT), norm = !!(k & K_NORMALIZE);
  int flat = !!(k & K_FLAT), points = !!(k & K_POINTS);
  unsigned lmask = (k >> 8) & 0xFF;
  int fog = (k >> 16) & 3, afunc = (k >> 18) & 7, clipmask = (k >> 21) & 0x3F;
  const char *q = flat ? "flat " : "";

  sb v = {0}, f = {0};
  sb_add (&v, "#version 300 es\nprecision highp float;\n"
          "layout(location=0) in vec4 a_pos;\n"
          "layout(location=1) in vec4 a_color;\n"
          "layout(location=2) in vec3 a_normal;\n"
          "layout(location=3) in vec4 a_tex0;\n"
          "layout(location=4) in vec4 a_tex1;\n"
          "uniform mat4 u_mvp, u_mv;\nuniform mat3 u_nm;\n"
          "uniform float u_point;\n"
          "%sout vec4 v_color;\n", q);
  if (k & K_WIDE)
    sb_add (&v, "layout(location=%d) in vec4 a_lother;\n"
            "layout(location=%d) in vec2 a_lside;\n"
            "uniform vec3 u_wide;\n", A_LOTHER, A_LSIDE);

  if (two) sb_add (&v, "%sout vec4 v_bcolor;\n", q);
  sb_add (&f, "#version 300 es\nprecision highp float;\n"
          "%sin vec4 v_color;\n", q);
  if (two) sb_add (&f, "%sin vec4 v_bcolor;\n", q);
  sb_add (&f, "out vec4 o_color;\n");
  if (k & K_SMOOTHL) {
    sb_add (&v, "out vec4 v_lc;\n");
    sb_add (&f, "in vec4 v_lc;\nuniform vec3 u_wide;\n");
  }

  for (int u = 0; u < MAX_UNITS; u++) {
    if (!((k >> (32 + 8*u)) & 1)) continue;
    sb_add (&v, "uniform mat4 u_tm%d;\nout vec4 v_tex%d;\n", u, u);
    if ((k >> (53 + 4*u)) & 15)
      sb_add (&v, "uniform vec4 u_tgo%d[2], u_tge%d[2];\n", u, u);
    sb_add (&f, "uniform sampler2D u_tex%d;\nuniform vec4 u_envc%d;\n"
            "uniform float u_lodb%d;\nin vec4 v_tex%d;\n", u, u, u, u);
  }
  if (fog) {
    sb_add (&v, "out float v_eyez;\n");
    sb_add (&f, "in float v_eyez;\nuniform vec4 u_fogc;\n"
            "uniform vec3 u_fogp;\n");  /* density, start, end */
  }
  if (afunc) sb_add (&f, "uniform float u_aref;\n");
  int logic = (k >> 31) & 1, lop = (k >> 27) & 15;
  if (logic) sb_add (&f, "uniform highp sampler2D u_dst;\n"
                     "uniform ivec2 u_dstorg;\n");
  for (int i = 0; i < MAX_CLIP; i++) {
    if (!(clipmask & (1 << i))) continue;
    sb_add (&v, "uniform vec4 u_clip%d;\nout float v_clip%d;\n", i, i);
    sb_add (&f, "in float v_clip%d;\n", i);
  }

  if (lighting) {
    sb_add (&v,
      "uniform vec4 u_mat0[5], u_mat1[5];\n" /* amb dif spec emis shin */
      "uniform vec4 u_lamb[%d], u_ldif[%d], u_lspec[%d], u_lpos[%d];\n"
      "uniform vec4 u_lspot[%d];\n"          /* dir.xyz, cos(cutoff) */
      "uniform vec4 u_latt[%d];\n"           /* kc kl kq exponent */
      "uniform vec4 u_model_amb;\n",
      MAX_LIGHTS, MAX_LIGHTS, MAX_LIGHTS, MAX_LIGHTS, MAX_LIGHTS, MAX_LIGHTS);
    sb_add (&v,
      "vec4 shade(vec3 P, vec3 N, vec4 amb, vec4 dif, vec4 spec, vec4 emis,\n"
      "           float shin) {\n"
      "  vec3 c = emis.rgb + amb.rgb * u_model_amb.rgb;\n");
    for (int i = 0; i < MAX_LIGHTS; i++) {
      if (!(lmask & (1u << i))) continue;
      sb_add (&v,
        "  {\n"
        "    vec4 lp = u_lpos[%d];\n"
        "    vec3 L; float att = 1.0;\n"
        "    if (lp.w == 0.0) { L = normalize(lp.xyz); }\n"
        "    else {\n"
        /* A positional light is the point lp.xyz / lp.w: menger and
           others give w = 0.1, i.e. ten times farther out. */
        "      vec3 d = lp.xyz / lp.w - P; float dist = length(d);\n"
        "      L = d / dist;\n"
        "      vec4 a = u_latt[%d];\n"
        "      att = 1.0 / max(a.x + a.y*dist + a.z*dist*dist, 1e-6);\n"
        "      vec4 sp = u_lspot[%d];\n"
        "      if (sp.w > -1.0) {\n"
        "        float s = dot(-L, normalize(sp.xyz));\n"
        "        att *= (s < sp.w) ? 0.0 : pow(max(s, 0.0), a.w);\n"
        "      }\n"
        "    }\n"
        "    float nl = dot(N, L);\n"
        "    vec3 lc = amb.rgb * u_lamb[%d].rgb;\n"
        "    if (nl > 0.0) {\n"
        "      lc += nl * dif.rgb * u_ldif[%d].rgb;\n"
        "      vec3 H = normalize(L + vec3(0.0, 0.0, 1.0));\n"
        "      float nh = max(dot(N, H), 0.0);\n"
        "      float sf = (shin == 0.0) ? 1.0 : pow(nh, shin);\n"
        "      lc += sf * spec.rgb * u_lspec[%d].rgb;\n"
        "    }\n"
        "    c += att * lc;\n"
        "  }\n", i, i, i, i, i, i);
    }
    sb_add (&v, "  return vec4(c, dif.a);\n}\n");
  }

  sb_add (&v, "void main() {\n"
          "  vec4 eye = u_mv * a_pos;\n"
          "  gl_Position = u_mvp * a_pos;\n");
  if (points) sb_add (&v, "  gl_PointSize = u_point;\n");
  if (k & K_SMOOTHL)
    /* An antialiased line, as Mesa draws it (draw_pipe_aaline.c): a
       rectangle around the segment, u_wide.x = width/2 + 0.5 (1 for
       1-pixel lines) to each side and half a pixel past each end, whose
       alpha is scaled by coverage = clamp(u_wide.x - |distance across|)
       * clamp(length/2 + 0.5 - |distance along from the middle|).
       a_lside: side (-1, +1), and which end (-1 first, +1 second).
       v_lc carries (across, along, length/2 + 0.5) in pixels, times w,
       and w: dividing by the interpolated w undoes the perspective
       correction (GLSL ES has no noperspective). */
    sb_add (&v,
      "  {\n"
      "    vec4 o = u_mvp * a_lother;\n"
      "    vec2 d = (o.xy / o.w - gl_Position.xy / gl_Position.w)"
      " * u_wide.yz;\n"
      "    float len = length(d);\n"
      "    vec2 u = len > 0.0 ? d / len : vec2(1.0, 0.0);\n"
      "    vec2 n = vec2(-u.y, u.x) * -a_lside.y;\n"
      "    vec2 off = n * a_lside.x * u_wide.x - u * 0.5;\n"
      "    gl_Position.xy += off / u_wide.yz * gl_Position.w;\n"
      "    float hl = len * 0.5 + 0.5;\n"
      "    v_lc = vec4(a_lside.x * u_wide.x, a_lside.y * hl, hl, 1.0)"
      " * gl_Position.w;\n"
      "  }\n");
  else if (k & K_WIDE)
    /* A wide line as GL rasterizes it without antialiasing (GLES 1.1
       section 3.4.2): the 1-pixel line swept along the minor axis, so
       an x-major line is widened vertically.  u_wide: half the width in
       pixels, and half the viewport size. */
    sb_add (&v,
      "  {\n"
      "    vec4 o = u_mvp * a_lother;\n"
      "    vec2 d = (o.xy / o.w - gl_Position.xy / gl_Position.w)"
      " * u_wide.yz;\n"
      "    vec2 off = abs(d.x) >= abs(d.y) ? vec2(0.0, u_wide.x / u_wide.z)\n"
      "                                    : vec2(u_wide.x / u_wide.y, 0.0);\n"
      "    gl_Position.xy += off * a_lside.x * gl_Position.w;\n"
      "  }\n");
  if (lighting) {
    sb_add (&v, "  vec3 P = eye.xyz / eye.w;\n"
            "  vec3 N = u_nm * a_normal;\n");
    if (norm) sb_add (&v, "  N = normalize(N);\n");
    /* Material colors: from the uniforms, or a_color for those that
       glColorMaterial's mode tracks, on the faces it names. */
    int cm = (k >> 48) & 7;
    const char *mat[2][4] = {
      { "u_mat0[0]", "u_mat0[1]", "u_mat0[2]", "u_mat0[3]" },
      { "u_mat1[0]", "u_mat1[1]", "u_mat1[2]", "u_mat1[3]" } };
    for (int f = 0; f < 2; f++) {
      if (!colormat || !((k >> (51 + f)) & 1)) continue;
      if (cm == 0 || cm == 1) mat[f][0] = "a_color";
      if (cm == 0 || cm == 2) mat[f][1] = "a_color";
      if (cm == 3) mat[f][2] = "a_color";
      if (cm == 4) mat[f][3] = "a_color";
    }
    sb_add (&v, "  v_color = clamp(shade(P, N, %s, %s, %s, %s,"
            " u_mat0[4].x), 0.0, 1.0);\n",
            mat[0][0], mat[0][1], mat[0][2], mat[0][3]);
    if (two)
      sb_add (&v, "  v_bcolor = clamp(shade(P, -N, %s, %s, %s, %s,"
              " u_mat1[4].x), 0.0, 1.0);\n",
              mat[1][0], mat[1][1], mat[1][2], mat[1][3]);
  } else {
    sb_add (&v, "  v_color = a_color;\n");
  }
  for (int u = 0; u < MAX_UNITS; u++)
    if ((k >> (32 + 8*u)) & 1)
    {
      int gen = (k >> (53 + 4*u)) & 15;
      if (!gen) {
        sb_add (&v, "  v_tex%d = u_tm%d * a_tex%d;\n", u, u, u);
        continue;
      }
      /* Generated s and t (glTexGen), then the texture matrix.  Sphere
         map as GL 1.x section 2.11.4: from the reflection r of the eye
         vector u off the eye normal n, m = 2 |r + (0, 0, 1)|. */
      sb_add (&v, "  {\n    vec4 tc = a_tex%d;\n", u);
      if ((gen & 3) == 3 || (gen >> 2) == 3)
        /* The normal as lighting gets it: normalized only under
           GL_NORMALIZE, as in Mesa. */
        sb_add (&v, "    vec3 su = normalize(eye.xyz / eye.w);\n"
                "    vec3 sn = %s(u_nm * a_normal);\n"
                "    vec3 sr = su - 2.0 * dot(sn, su) * sn;\n"
                "    float sm = 2.0 * length(sr + vec3(0.0, 0.0, 1.0));\n",
                norm ? "normalize" : "");
      for (int c = 0; c < 2; c++) {
        int g = (gen >> (2*c)) & 3;
        const char *comp = c ? "t" : "s";
        if (g == 1)
          sb_add (&v, "    tc.%s = dot(u_tgo%d[%d], a_pos);\n", comp, u, c);
        else if (g == 2)
          sb_add (&v, "    tc.%s = dot(u_tge%d[%d], eye);\n", comp, u, c);
        else if (g == 3)
          sb_add (&v, "    tc.%s = sr.%s / sm + 0.5;\n", comp, c ? "y" : "x");
      }
      sb_add (&v, "    v_tex%d = u_tm%d * tc;\n  }\n", u, u);
    }
  if (fog) sb_add (&v, "  v_eyez = abs(eye.z / eye.w);\n");
  for (int i = 0; i < MAX_CLIP; i++)
    if (clipmask & (1 << i))
      sb_add (&v, "  v_clip%d = dot(u_clip%d, eye);\n", i, i);
  sb_add (&v, "}\n");

  /* Fragment */
  sb_add (&f, "void main() {\n");
  for (int i = 0; i < MAX_CLIP; i++)
    if (clipmask & (1 << i)) sb_add (&f, "  if (v_clip%d < 0.0) discard;\n", i);
  if (two && !(k & K_WIDE))  /* lines are always front facing */
    sb_add (&f, "  vec4 c = gl_FrontFacing ? v_color : v_bcolor;\n");
  else
    sb_add (&f, "  vec4 c = v_color;\n");
  for (int u = 0; u < MAX_UNITS; u++) {
    unsigned bits = (k >> (32 + 8*u)) & 0xFF;
    if (!(bits & 1)) continue;
    int env = (bits >> 1) & 7, fmt = (bits >> 4) & 7;
    sb_add (&f, "  {\n    vec4 t = texture(u_tex%d, v_tex%d.xy / v_tex%d.w,"
            " u_lodb%d);\n",
            u, u, u, u);
    /* GLES 1.1 spec, tables 3.15 and 3.16.  fmt: 1 A, 2 L, 3 LA, 4 RGB,
       5 RGBA.  Sampling L gives (L,L,L,1); A gives (0,0,0,A). */
    int has_rgb = fmt != 1, has_a = fmt == 1 || fmt == 3 || fmt == 5;
    const char *rgb = "c.rgb", *a = "c.a";
    char rgbbuf[160];
    switch (env) {
    case 1: /* REPLACE */
      rgb = has_rgb ? "t.rgb" : "c.rgb";
      a = has_a ? "t.a" : "c.a";
      break;
    case 2: /* DECAL */
      if (fmt == 4) rgb = "t.rgb";
      else if (fmt == 5) rgb = "mix(c.rgb, t.rgb, t.a)";
      break;
    case 3: /* BLEND */
      if (has_rgb) {
        snprintf (rgbbuf, sizeof(rgbbuf),
                  "mix(c.rgb, u_envc%d.rgb, t.rgb)", u);
        rgb = rgbbuf;
      }
      a = has_a ? "c.a * t.a" : "c.a";
      break;
    case 4: /* ADD */
      rgb = has_rgb ? "c.rgb + t.rgb" : "c.rgb";
      a = has_a ? "c.a * t.a" : "c.a";
      break;
    default: /* MODULATE */
      rgb = has_rgb ? "c.rgb * t.rgb" : "c.rgb";
      a = has_a ? "c.a * t.a" : "c.a";
      break;
    }
    sb_add (&f, "    c = clamp(vec4(%s, %s), 0.0, 1.0);\n  }\n", rgb, a);
  }
  if (fog) {
    if (fog == 1)
      sb_add (&f, "  float ff = (u_fogp.z - v_eyez) / (u_fogp.z - u_fogp.y);\n");
    else if (fog == 2)
      sb_add (&f, "  float ff = exp(-u_fogp.x * v_eyez);\n");
    else
      sb_add (&f, "  float ff = exp(-pow(u_fogp.x * v_eyez, 2.0));\n");
    sb_add (&f, "  c.rgb = mix(u_fogc.rgb, c.rgb, clamp(ff, 0.0, 1.0));\n");
  }
  if (k & K_SMOOTHL)
    sb_add (&f, "  {\n    vec3 l = v_lc.xyz / v_lc.w;\n"
            "    c.a *= clamp(u_wide.x - abs(l.x), 0.0, 1.0) *"
            " clamp(l.z - abs(l.y), 0.0, 1.0);\n  }\n");
  if (afunc)
    sb_add (&f, "  { float a = c.a, r = u_aref; if (!(%s)) discard; }\n",
            afunc_glsl[afunc - 1]);
  if (logic)
    /* On 8-bit channels, as GL does on the framebuffer's bits.  Alpha is
       the fragment's: the canvas has none. */
    sb_add (&f,
      "  {\n"
      "    uvec4 s = uvec4(round(clamp(c, 0.0, 1.0) * 255.0));\n"
      "    uvec4 d = uvec4(round(texelFetch(u_dst,\n"
      "                ivec2(gl_FragCoord.xy) - u_dstorg, 0) * 255.0));\n"
      "    uvec4 r = (%s) & 255u;\n"
      "    c = vec4(vec3(r.rgb) / 255.0, c.a);\n"
      "  }\n", logic_glsl[lop]);
  sb_add (&f, "  o_color = c;\n}\n");

  GLuint vs = compile (GL_VERTEX_SHADER, v.s);
  GLuint fs = compile (GL_FRAGMENT_SHADER, f.s);
  GLuint p = glCreateProgram();
  glAttachShader (p, vs);
  glAttachShader (p, fs);
  glLinkProgram (p);
  GLint ok = 0;
  glGetProgramiv (p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetProgramInfoLog (p, sizeof(log), NULL, log);
    fprintf (stderr, "gles1: link failed: %s\n", log);
  }
  glDeleteShader (vs);
  glDeleteShader (fs);
  free (v.s);
  free (f.s);

  if (S.nprograms >= S.programs_size) {
    S.programs_size = S.programs_size ? S.programs_size * 2 : 16;
    S.programs = realloc (S.programs, S.programs_size * sizeof(*S.programs));
  }
  program *pr = &S.programs[S.nprograms++];
  memset (pr, 0, sizeof(*pr));
  pr->key = k;
  pr->prog = p;
  pr->gen = ~0u;
#define LOC(field, name) pr->field = glGetUniformLocation (p, name)
  LOC (u_mvp, "u_mvp"); LOC (u_mv, "u_mv"); LOC (u_nm, "u_nm");
  LOC (u_point, "u_point");
  LOC (u_model_amb, "u_model_amb");
  LOC (u_fogc, "u_fogc"); LOC (u_fogp, "u_fogp"); LOC (u_aref, "u_aref");
  LOC (u_dst, "u_dst"); LOC (u_dstorg, "u_dstorg"); LOC (u_wide, "u_wide");
  char nm[32];
  for (int u = 0; u < MAX_UNITS; u++) {
    snprintf (nm, sizeof(nm), "u_tm%d", u);   LOC (u_tm[u], nm);
    snprintf (nm, sizeof(nm), "u_tex%d", u);  LOC (u_tex[u], nm);
    snprintf (nm, sizeof(nm), "u_envc%d", u); LOC (u_envc[u], nm);
    snprintf (nm, sizeof(nm), "u_tgo%d", u);  LOC (u_tgo[u], nm);
    snprintf (nm, sizeof(nm), "u_tge%d", u);  LOC (u_tge[u], nm);
    snprintf (nm, sizeof(nm), "u_lodb%d", u); LOC (u_lodb[u], nm);
  }
  pr->u_mat[0][0] = glGetUniformLocation (p, "u_mat0");
  pr->u_mat[1][0] = glGetUniformLocation (p, "u_mat1");
  for (int i = 0; i < MAX_LIGHTS; i++) {
    snprintf (nm, sizeof(nm), "u_lamb[%d]", i);  LOC (u_lamb[i], nm);
    snprintf (nm, sizeof(nm), "u_ldif[%d]", i);  LOC (u_ldif[i], nm);
    snprintf (nm, sizeof(nm), "u_lspec[%d]", i); LOC (u_lspec[i], nm);
    snprintf (nm, sizeof(nm), "u_lpos[%d]", i);  LOC (u_lpos[i], nm);
    snprintf (nm, sizeof(nm), "u_lspot[%d]", i); LOC (u_lspot[i], nm);
    snprintf (nm, sizeof(nm), "u_latt[%d]", i);  LOC (u_latt[i], nm);
  }
  for (int i = 0; i < MAX_CLIP; i++) {
    snprintf (nm, sizeof(nm), "u_clip%d", i); LOC (u_clip[i], nm);
  }
#undef LOC
  return pr;
}

static program *
get_program (ff_key k)
{
  for (int i = 0; i < S.nprograms; i++)
    if (S.programs[i].key == k) return &S.programs[i];
  return build_program (k);
}

static void
upload_uniforms (program *p)
{
  if (p->gen == S.gen) return;
  p->gen = S.gen;

  const GLfloat *mv = S.mv[S.mv_depth].m;
  GLfloat mvp[16];
  mat_mul (mvp, S.proj[S.proj_depth].m, mv);
  glUniformMatrix4fv (p->u_mvp, 1, GL_FALSE, mvp);
  glUniformMatrix4fv (p->u_mv, 1, GL_FALSE, mv);
  /* Aliased points are drawn at a whole-pixel size: GL rounds the size
     to the nearest integer, and Mesa (llvmpipe) rounds halves down, so
     cubicgrid's 2.5 draws 2x2 dots, not a mix of 2s and 3s. */
  if (p->u_point >= 0)
    glUniform1f (p->u_point, fmaxf (1, ceilf (S.point_size - 0.5f)));

  if (p->u_nm >= 0) {
    /* Normal matrix: inverse transpose of the upper 3x3 of the modelview,
       which is the cofactor matrix divided by the determinant. */
    GLfloat a00 = mv[0], a01 = mv[4], a02 = mv[8];
    GLfloat a10 = mv[1], a11 = mv[5], a12 = mv[9];
    GLfloat a20 = mv[2], a21 = mv[6], a22 = mv[10];
    GLfloat c00 = a11*a22 - a12*a21, c01 = -(a10*a22 - a12*a20),
            c02 = a10*a21 - a11*a20;
    GLfloat c10 = -(a01*a22 - a02*a21), c11 = a00*a22 - a02*a20,
            c12 = -(a00*a21 - a01*a20);
    GLfloat c20 = a01*a12 - a02*a11, c21 = -(a00*a12 - a02*a10),
            c22 = a00*a11 - a01*a10;
    GLfloat det = a00*c00 + a01*c01 + a02*c02;
    if (det == 0) det = 1;
    GLfloat nm[9] = {           /* column-major */
      c00/det, c10/det, c20/det,
      c01/det, c11/det, c21/det,
      c02/det, c12/det, c22/det };
    glUniformMatrix3fv (p->u_nm, 1, GL_FALSE, nm);
  }

  for (int u = 0; u < MAX_UNITS; u++) {
    if (p->u_tm[u] < 0) continue;
    tex_unit *t = &S.units[u];
    glUniformMatrix4fv (p->u_tm[u], 1, GL_FALSE, t->stack[t->depth].m);
    glUniform1i (p->u_tex[u], u);
    glUniform4fv (p->u_envc[u], 1, t->env_color);
    if (p->u_tgo[u] >= 0) glUniform4fv (p->u_tgo[u], 2, t->gen_obj[0]);
    if (p->u_lodb[u] >= 0) {
      tex_info *ti = tex_find (t->bound, 0);
      glUniform1f (p->u_lodb[u], ti ? ti->lod_bias : 0);
    }
    if (p->u_tge[u] >= 0) glUniform4fv (p->u_tge[u], 2, t->gen_eye[0]);
  }

  if (p->key & K_LIGHTING) {
    GLfloat mats[2][20];
    for (int fside = 0; fside < 2; fside++) {
      material *m = &S.mat[fside];
      memcpy (mats[fside] + 0,  m->ambient, 16);
      memcpy (mats[fside] + 4,  m->diffuse, 16);
      memcpy (mats[fside] + 8,  m->specular, 16);
      memcpy (mats[fside] + 12, m->emission, 16);
      mats[fside][16] = m->shininess;
      mats[fside][17] = mats[fside][18] = mats[fside][19] = 0;
      if (p->u_mat[fside][0] >= 0)
        glUniform4fv (p->u_mat[fside][0], 5, mats[fside]);
    }
    glUniform4fv (p->u_model_amb, 1, S.model_ambient);
    for (int i = 0; i < MAX_LIGHTS; i++) {
      if (p->u_lpos[i] < 0) continue;
      light *l = &S.lights[i];
      glUniform4fv (p->u_lamb[i], 1, l->ambient);
      glUniform4fv (p->u_ldif[i], 1, l->diffuse);
      glUniform4fv (p->u_lspec[i], 1, l->specular);
      glUniform4fv (p->u_lpos[i], 1, l->position);
      GLfloat spot[4] = { l->spot_dir[0], l->spot_dir[1], l->spot_dir[2],
                          l->spot_cutoff >= 180 ? -2.0f :
                          (GLfloat) cos (l->spot_cutoff * M_PI / 180) };
      glUniform4fv (p->u_lspot[i], 1, spot);
      GLfloat att[4] = { l->atten[0], l->atten[1], l->atten[2], l->spot_exp };
      glUniform4fv (p->u_latt[i], 1, att);
    }
  }
  if (p->u_fogc >= 0) {
    glUniform4fv (p->u_fogc, 1, S.fog_color);
    glUniform3f (p->u_fogp, S.fog_density, S.fog_start, S.fog_end);
  }
  if (p->u_aref >= 0) glUniform1f (p->u_aref, S.alpha_ref);
  for (int i = 0; i < MAX_CLIP; i++)
    if (p->u_clip[i] >= 0) glUniform4fv (p->u_clip[i], 1, S.clip_eq[i]);
}


/***************************************************************************
  Drawing
 */

static int
type_size (GLenum t)
{
  switch (t) {
  case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
  case GL_SHORT: case GL_UNSIGNED_SHORT: return 2;
  default: return 4;
  }
}

static GLsizeiptr
stream_alloc (GLsizeiptr bytes)
{
  bytes = (bytes + 15) & ~15;
  if (S.vbo_used + bytes > S.vbo_size) {
    GLsizeiptr sz = S.vbo_size ? S.vbo_size : 1 << 20;
    while (sz < bytes) sz *= 2;
    S.vbo_size = sz;
    REAL(glBindBuffer) (GL_ARRAY_BUFFER, S.stream_vbo);
    glBufferData (GL_ARRAY_BUFFER, sz, NULL, GL_STREAM_DRAW);  /* orphan */
    S.vbo_used = 0;
  }
  GLsizeiptr off = S.vbo_used;
  S.vbo_used += bytes;
  return off;
}

static GLsizeiptr
client_bytes (const client_array *a, GLsizei count)
{
  int esize = a->size * type_size (a->type);
  int stride = a->stride ? a->stride : esize;
  return (((GLsizeiptr) (count - 1) * stride + esize) + 15) & ~15;
}

/* Make room in the streaming VBO for all of a draw's client arrays at
   once.  Orphaning it (glBufferData) between two of them would throw
   away the ones already uploaded: the draw then read zeros for, say, its
   positions, and drew nothing (cityflow went blank whenever the buffer
   wrapped around). */
static void
stream_reserve (GLsizeiptr bytes)
{
  if (S.vbo_used + bytes <= S.vbo_size) return;
  GLsizeiptr sz = S.vbo_size ? S.vbo_size : 1 << 20;
  while (sz < bytes) sz *= 2;
  S.vbo_size = sz;
  REAL(glBindBuffer) (GL_ARRAY_BUFFER, S.stream_vbo);
  glBufferData (GL_ARRAY_BUFFER, sz, NULL, GL_STREAM_DRAW);  /* orphan */
  S.vbo_used = 0;
}

/* Points attribute `loc` at array `a` for vertices [first, first+count).
   Client-memory arrays are copied into the streaming VBO so that vertex
   `first` lands at index 0; buffer-backed ones are used in place. */
static void
bind_array (int loc, client_array *a, GLint first, GLsizei count,
            int normalized_ok)
{
  int esize = a->size * type_size (a->type);
  int stride = a->stride ? a->stride : esize;
  GLboolean norm = (normalized_ok && a->type != GL_FLOAT) ? GL_TRUE : GL_FALSE;
  glEnableVertexAttribArray (loc);
  if (a->buffer) {
    REAL(glBindBuffer) (GL_ARRAY_BUFFER, a->buffer);
    glVertexAttribPointer (loc, a->size, a->type, norm, stride,
                           (const char *) a->ptr + (intptr_t) first * stride);
  } else {
    GLsizeiptr bytes = (GLsizeiptr) (count - 1) * stride + esize;
    GLsizeiptr off = stream_alloc (bytes);
    REAL(glBindBuffer) (GL_ARRAY_BUFFER, S.stream_vbo);
    glBufferSubData (GL_ARRAY_BUFFER, off, bytes,
                     (const char *) a->ptr + (intptr_t) first * stride);
    glVertexAttribPointer (loc, a->size, a->type, norm, stride,
                           (const void *) (intptr_t) off);
  }
}

/* For a draw with a logic op: copy the viewport's part of the draw
   framebuffer into a texture for the shader to read, and turn blending
   off (GL ignores it while a logic op is on). */
static GLboolean logic_blend_off;

static void
setup_logic_op (program *p)
{
  static GLuint tex;
  static GLint tex_w, tex_h;
  GLint vp[4], draw = 0, read = 0;
  REAL(glGetIntegerv) (GL_VIEWPORT, vp);
  if (vp[2] <= 0 || vp[3] <= 0) return;
  REAL(glActiveTexture) (GL_TEXTURE0 + LOGIC_UNIT);
  if (!tex) {
    glGenTextures (1, &tex);
    REAL(glBindTexture) (GL_TEXTURE_2D, tex);
    REAL(glTexParameteri) (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    REAL(glTexParameteri) (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  } else {
    REAL(glBindTexture) (GL_TEXTURE_2D, tex);
  }
  if (vp[2] > tex_w || vp[3] > tex_h) {
    tex_w = vp[2] > tex_w ? vp[2] : tex_w;
    tex_h = vp[3] > tex_h ? vp[3] : tex_h;
    /* RGB: the canvas has no alpha, and a copy may not add any. */
    REAL(glTexImage2D) (GL_TEXTURE_2D, 0, GL_RGB, tex_w, tex_h, 0,
                        GL_RGB, GL_UNSIGNED_BYTE, NULL);
  }
  REAL(glGetIntegerv) (GL_DRAW_FRAMEBUFFER_BINDING, &draw);
  REAL(glGetIntegerv) (GL_READ_FRAMEBUFFER_BINDING, &read);
  if (read != draw) glBindFramebuffer (GL_READ_FRAMEBUFFER, draw);
  /* glCopyTexSubImage2D is not scissored, so this is the whole viewport. */
  REAL(glCopyTexSubImage2D) (GL_TEXTURE_2D, 0, 0, 0,
                             vp[0], vp[1], vp[2], vp[3]);
  if (read != draw) glBindFramebuffer (GL_READ_FRAMEBUFFER, read);
  REAL(glActiveTexture) (active_real);
  glUniform1i (p->u_dst, LOGIC_UNIT);
  glUniform2i (p->u_dstorg, vp[0], vp[1]);

  char *st = real_cap_state (GL_BLEND);
  GLboolean blend = (st && *st) ? *st == 2 : REAL(glIsEnabled) (GL_BLEND);
  if (st) *st = blend ? 2 : 1;
  if (blend) {
    REAL(glDisable) (GL_BLEND);
    logic_blend_off = GL_TRUE;
  }
}

static void
setup_draw (GLenum mode, GLint first, GLsizei count)
{
  if (!S.vao) {
    glGenVertexArrays (1, &S.vao);
    glGenBuffers (1, &S.stream_vbo);
    glGenBuffers (1, &S.stream_ibo);
  }
  REAL(glBindVertexArray) (S.vao);

  S.cm_seq = 0;
  program *p = get_program (current_key (mode));
  build_stale_mipmaps (p->key);
  if (S.current_program != p->prog) {
    REAL(glUseProgram) (p->prog);
    S.current_program = p->prog;
  }
  upload_uniforms (p);
  if (p->u_dst >= 0) setup_logic_op (p);

  int use_normal = S.normal_a.enabled &&
    ((p->key & K_LIGHTING) || (p->key >> 53) & 0xFF);  /* or texgen */
  int use_tex[MAX_UNITS];
  for (int u = 0; u < MAX_UNITS; u++)
    use_tex[u] = S.texc[u].enabled && ((p->key >> (32 + 8*u)) & 1);
  GLsizeiptr need = 0;
  if (S.vertex.enabled && !S.vertex.buffer)
    need += client_bytes (&S.vertex, count);
  if (S.color_a.enabled && !S.color_a.buffer)
    need += client_bytes (&S.color_a, count);
  if (use_normal && !S.normal_a.buffer)
    need += client_bytes (&S.normal_a, count);
  for (int u = 0; u < MAX_UNITS; u++)
    if (use_tex[u] && !S.texc[u].buffer)
      need += client_bytes (&S.texc[u], count);
  if (S.wide)
    need += client_bytes (&S.lother, count) + client_bytes (&S.lside, count);
  stream_reserve (need);
  if (S.wide) {
    GLint vp[4];
    REAL(glGetIntegerv) (GL_VIEWPORT, vp);
    GLfloat hw = !S.line_smooth ? S.line_width / 2
               : S.line_width <= 1 ? 1 : S.line_width / 2 + 0.5f;
    glUniform3f (p->u_wide, hw, vp[2] / 2.0f, vp[3] / 2.0f);
    bind_array (A_LOTHER, &S.lother, first, count, 0);
    bind_array (A_LSIDE, &S.lside, first, count, 0);
  }

  if (S.vertex.enabled) bind_array (A_POS, &S.vertex, first, count, 0);
  else { glDisableVertexAttribArray (A_POS);
         glVertexAttrib4f (A_POS, 0, 0, 0, 1); }

  if (S.color_a.enabled) bind_array (A_COLOR, &S.color_a, first, count, 1);
  else { glDisableVertexAttribArray (A_COLOR);
         glVertexAttrib4fv (A_COLOR, S.color); }

  if (use_normal)
    bind_array (A_NORMAL, &S.normal_a, first, count, 1);
  else { glDisableVertexAttribArray (A_NORMAL);
         glVertexAttrib4f (A_NORMAL, S.normal[0], S.normal[1], S.normal[2], 0); }

  for (int u = 0; u < MAX_UNITS; u++) {
    int loc = A_TEX0 + u;
    if (use_tex[u])
      bind_array (loc, &S.texc[u], first, count, 0);
    else { glDisableVertexAttribArray (loc);
           glVertexAttrib4fv (loc, S.texcoord[u]); }
  }
}

static void
finish_draw (void)
{
  if (logic_blend_off) {
    REAL(glEnable) (GL_BLEND);
    logic_blend_off = GL_FALSE;
  }
  REAL(glBindVertexArray) (S.user_vao);
  REAL(glBindBuffer) (GL_ARRAY_BUFFER, S.array_buffer);
  if (S.user_program && S.current_program != S.user_program) {
    REAL(glUseProgram) (S.user_program);
    S.current_program = S.user_program;
  }
}

#define GL_QUADS      0x0007
#define GL_QUAD_STRIP 0x0008
#define GL_POLYGON    0x0009

static void draw_elements (GLenum mode, GLsizei count, GLenum type,
                           const void *indices, int client_indices);

/* Desktop GL primitives that GLES lacks.  jwzgles converts them inside
   glBegin/glEnd, but not in glDrawArrays (flurry draws GL_QUADS arrays). */
static void
draw_quads (GLint first, GLsizei count)
{
  GLsizei nq = count / 4;
  if (nq <= 0) return;
  GLuint *idx = malloc ((size_t) nq * 6 * sizeof(GLuint));
  for (GLsizei q = 0; q < nq; q++) {
    GLuint b = first + 4 * q;
    GLuint *o = idx + 6 * q;
    o[0] = b; o[1] = b + 1; o[2] = b + 2;
    o[3] = b; o[4] = b + 2; o[5] = b + 3;
  }
  draw_elements (GL_TRIANGLES, nq * 6, GL_UNSIGNED_INT, idx, 1);
  free (idx);
}

/* Wide lines.  WebGL only draws 1-pixel lines, so a line drawn wider
   becomes a quad per segment: its four corners are copies of the two
   endpoints' vertices, each also given the other endpoint's position
   and its side and end (-1, +1), and the K_WIDE vertex shader moves the
   corners apart along the line's minor axis by half the width.  Many GL
   hacks draw wireframes and outlines with glLineWidth (gravitywell,
   glplanet, handsy, cage, ...).  Antialiased lines (GL_LINE_SMOOTH, also
   common: gravitywell, gflux, boing, ...) take the same path, whatever
   their width, with K_SMOOTHL's coverage. */

/* WebGL 2's getBufferSubData; Emscripten has it, gl3.h doesn't declare it. */
void glGetBufferSubData (GLenum, GLintptr, GLsizeiptr, void *);

static int
wide_lines (GLenum mode)
{
  return (mode == GL_LINES || mode == GL_LINE_STRIP || mode == GL_LINE_LOOP)
    && (S.line_width > 1 || S.line_smooth);
}

/* Elements [lo, hi] of array `a`, as a client pointer to element `lo`
   with a's stride.  Buffer-backed arrays (jwzgles' display lists) are read
   back into *owned. */
static const char *
fetch_array (const client_array *a, unsigned lo, unsigned hi, void **owned)
{
  int esize = a->size * type_size (a->type);
  int stride = a->stride ? a->stride : esize;
  *owned = NULL;
  if (!a->buffer) return (const char *) a->ptr + (size_t) lo * stride;
  GLsizeiptr bytes = (GLsizeiptr) (hi - lo) * stride + esize;
  *owned = malloc (bytes);
  REAL(glBindBuffer) (GL_ARRAY_BUFFER, a->buffer);
  glGetBufferSubData (GL_ARRAY_BUFFER,
                      (intptr_t) a->ptr + (intptr_t) lo * stride,
                      bytes, *owned);
  REAL(glBindBuffer) (GL_ARRAY_BUFFER, S.array_buffer);
  return *owned;
}

/* Copies, for each corner, the element of `a` its vertex comes from
   (src[corner]), into a packed client array. */
static void
gather_array (client_array *a, unsigned lo, unsigned hi,
              const unsigned *src, GLsizei ncorners, void **mem)
{
  void *owned;
  const char *base = fetch_array (a, lo, hi, &owned);
  int esize = a->size * type_size (a->type);
  int stride = a->stride ? a->stride : esize;
  char *out = malloc ((size_t) ncorners * esize + 1);
  for (GLsizei i = 0; i < ncorners; i++)
    memcpy (out + (size_t) i * esize,
            base + (size_t) (src[i] - lo) * stride, esize);
  free (owned);
  a->ptr = out;
  a->stride = 0;
  a->buffer = 0;
  *mem = out;
}

/* `vi`: the n vertex indices of a GL_LINES, GL_LINE_STRIP or GL_LINE_LOOP
   draw, in order. */
static void
draw_wide_lines (GLenum mode, const unsigned *vi, GLsizei n)
{
  GLsizei ns = mode == GL_LINES ? n / 2
             : mode == GL_LINE_STRIP ? n - 1
             : n >= 2 ? n : 0;
  if (ns <= 0) return;

  /* For each corner: its vertex, and the other endpoint's. */
  unsigned *src = malloc ((size_t) ns * 8 * sizeof(unsigned));
  unsigned *oth = src + (size_t) ns * 4;
  unsigned lo = ~0u, hi = 0;
  for (GLsizei s = 0; s < ns; s++) {
    unsigned a = mode == GL_LINES ? vi[2*s] : vi[s];
    unsigned b = mode == GL_LINES ? vi[2*s + 1] : vi[(s + 1) % n];
    src[4*s] = src[4*s + 1] = a;  oth[4*s] = oth[4*s + 1] = b;
    src[4*s + 2] = src[4*s + 3] = b;  oth[4*s + 2] = oth[4*s + 3] = a;
    if (a < lo) lo = a;  if (a > hi) hi = a;
    if (b < lo) lo = b;  if (b > hi) hi = b;
  }

  client_array save_v = S.vertex, save_c = S.color_a, save_n = S.normal_a;
  client_array save_t[MAX_UNITS];
  memcpy (save_t, S.texc, sizeof(save_t));
  void *mem[4 + MAX_UNITS] = { 0 };
  GLsizei nc = ns * 4;

  if (S.vertex.enabled) {
    S.lother = S.vertex;
    gather_array (&S.lother, lo, hi, oth, nc, &mem[0]);
    gather_array (&S.vertex, lo, hi, src, nc, &mem[1]);
  } else {
    S.lother = S.vertex;   /* constant attribute: no offset */
  }
  if (S.color_a.enabled)  gather_array (&S.color_a, lo, hi, src, nc, &mem[2]);
  if (S.normal_a.enabled) gather_array (&S.normal_a, lo, hi, src, nc, &mem[3]);
  for (int u = 0; u < MAX_UNITS; u++)
    if (S.texc[u].enabled)
      gather_array (&S.texc[u], lo, hi, src, nc, &mem[4 + u]);

  GLfloat *side = malloc ((size_t) nc * 2 * sizeof(GLfloat));
  for (GLsizei i = 0; i < nc; i++) {
    side[2*i] = (i & 1) ? 1 : -1;        /* which side */
    side[2*i + 1] = (i & 2) ? 1 : -1;    /* which end */
  }
  S.lside.enabled = GL_TRUE;
  S.lside.size = 2; S.lside.type = GL_FLOAT; S.lside.stride = 0;
  S.lside.buffer = 0; S.lside.ptr = side;

  /* Corners a-, a+, b-, b+.  Both triangles end on b, the line's
     provoking vertex for flat shading. */
  GLuint *idx = malloc ((size_t) ns * 6 * sizeof(GLuint));
  for (GLsizei s = 0; s < ns; s++) {
    GLuint c = 4 * s, *o = idx + 6 * s;
    o[0] = c; o[1] = c + 1; o[2] = c + 3;
    o[3] = c; o[4] = c + 3; o[5] = c + 2;
  }

  /* Lines are never culled or polygon-offset; their quads must not be. */
  GLenum poly_caps[2] = { GL_CULL_FACE, GL_POLYGON_OFFSET_FILL };
  GLboolean poly_on[2];
  for (int i = 0; i < 2; i++) {
    char *st = real_cap_state (poly_caps[i]);
    poly_on[i] = (st && *st) ? *st == 2 : REAL(glIsEnabled) (poly_caps[i]);
    if (st) *st = poly_on[i] ? 2 : 1;
    if (poly_on[i]) REAL(glDisable) (poly_caps[i]);
  }

  S.wide = 1;
  if (S.vertex.enabled) draw_elements (GL_TRIANGLES, ns * 6, GL_UNSIGNED_INT,
                                       idx, 1);
  S.wide = 0;
  for (int i = 0; i < 2; i++)
    if (poly_on[i]) REAL(glEnable) (poly_caps[i]);
  REAL(glBindVertexArray) (S.vao);
  glDisableVertexAttribArray (A_LOTHER);
  glDisableVertexAttribArray (A_LSIDE);
  REAL(glBindVertexArray) (S.user_vao);

  S.vertex = save_v; S.color_a = save_c; S.normal_a = save_n;
  memcpy (S.texc, save_t, sizeof(save_t));
  for (int i = 0; i < 4 + MAX_UNITS; i++) free (mem[i]);
  free (side);
  free (idx);
  free (src);
}

/* GL hacks draw into a canvas with alpha (see xss_js_create_gl in
   library_xss.js), which the page would composite with: jwxyz-web.c calls
   this at the end of each frame to set it to 1, so the canvas shows what
   a native window, which has no transparency, would.  Called from outside
   jwzgles, so through our own entry points. */
void
gles1_opaque_alpha (void)
{
  GLboolean mask[4], scissor = glIsEnabled (GL_SCISSOR_TEST);
  GLfloat clear[4];
  GLint fb = 0;
  glGetBooleanv (GL_COLOR_WRITEMASK, mask);
  glGetFloatv (GL_COLOR_CLEAR_VALUE, clear);
  glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &fb);
  if (fb) glBindFramebuffer (GL_DRAW_FRAMEBUFFER, 0);
  if (scissor) glDisable (GL_SCISSOR_TEST);
  glColorMask (0, 0, 0, 1);
  glClearColor (0, 0, 0, 1);
  glClear (GL_COLOR_BUFFER_BIT);
  glColorMask (mask[0], mask[1], mask[2], mask[3]);
  glClearColor (clear[0], clear[1], clear[2], clear[3]);
  if (scissor) glEnable (GL_SCISSOR_TEST);
  if (fb) glBindFramebuffer (GL_DRAW_FRAMEBUFFER, fb);
}

void
WRAP(glDrawArrays) (GLenum mode, GLint first, GLsizei count)
{
  ff_init();
  if (S.user_program || count <= 0) {   /* the app's own shaders */
    if (count > 0) REAL(glDrawArrays) (mode, first, count);
    return;
  }
  if (mode == GL_QUADS) { draw_quads (first, count); return; }
  if (mode == GL_QUAD_STRIP) { mode = GL_TRIANGLE_STRIP; count &= ~1; }
  if (mode == GL_POLYGON) mode = GL_TRIANGLE_FAN;
  if (wide_lines (mode)) {
    unsigned *vi = malloc ((size_t) count * sizeof(unsigned));
    for (GLsizei i = 0; i < count; i++) vi[i] = first + i;
    draw_wide_lines (mode, vi, count);
    free (vi);
    return;
  }
  setup_draw (mode, first, count);
  REAL(glDrawArrays) (mode, 0, count);
  finish_draw ();
}

void
WRAP(glDrawElements) (GLenum mode, GLsizei count, GLenum type,
                      const void *indices)
{
  ff_init();
  if (S.user_program || count <= 0) {
    if (count > 0) REAL(glDrawElements) (mode, count, type, indices);
    return;
  }
  if (mode == GL_QUADS && !S.element_buffer) {
    GLsizei nq = count / 4;
    int isz = type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
    GLuint *idx = malloc ((size_t) nq * 6 * sizeof(GLuint) + 1);
    for (GLsizei i = 0; i < nq * 4; i++) {
      GLuint v = (isz == 1) ? ((const uint8_t *) indices)[i]
               : (isz == 2) ? ((const uint16_t *) indices)[i]
               : ((const uint32_t *) indices)[i];
      static const int at[4][2] = { {0, 3}, {1, -1}, {2, 4}, {5, -1} };
      GLuint *o = idx + 6 * (i / 4);
      o[at[i % 4][0]] = v;
      if (at[i % 4][1] >= 0) o[at[i % 4][1]] = v;
    }
    draw_elements (GL_TRIANGLES, nq * 6, GL_UNSIGNED_INT, idx, 1);
    free (idx);
    return;
  }
  if (mode == GL_QUAD_STRIP) { mode = GL_TRIANGLE_STRIP; count &= ~1; }
  if (mode == GL_POLYGON) mode = GL_TRIANGLE_FAN;
  if (wide_lines (mode) && !S.element_buffer) {
    int isz = type_size (type);
    unsigned *vi = malloc ((size_t) count * sizeof(unsigned));
    for (GLsizei i = 0; i < count; i++)
      vi[i] = (isz == 1) ? ((const uint8_t *) indices)[i]
            : (isz == 2) ? ((const uint16_t *) indices)[i]
            : ((const uint32_t *) indices)[i];
    draw_wide_lines (mode, vi, count);
    free (vi);
    return;
  }
  draw_elements (mode, count, type, indices, !S.element_buffer);
}

/* client_indices: `indices` points at the indices, whatever the element
   buffer binding; else it is an offset into the bound element buffer. */
static void
draw_elements (GLenum mode, GLsizei count, GLenum type,
               const void *indices, int client_indices)
{
  if (count <= 0) return;
  /* Find the index range so client arrays can be uploaded compactly,
     then rebase the indices to start at 0. */
  const void *idx = indices;
  void *tmp = NULL;
  if (!client_indices) {
    /* Indices live in a buffer object: we can't scan them cheaply, so
       upload whole client arrays.  jwzgles only uses client indices, so
       this path is rare. */
    if (S.vertex.enabled && !S.vertex.buffer)
      ff_warn_once ("buffer indices with client arrays");
    setup_draw (mode, 0, 65536);
    REAL(glBindVertexArray) (S.vao);
    REAL(glBindBuffer) (GL_ELEMENT_ARRAY_BUFFER, S.element_buffer);
    REAL(glDrawElements) (mode, count, type, indices);
    finish_draw ();
    return;
  }

  unsigned lo = ~0u, hi = 0;
  int isz = type_size (type);
  for (GLsizei i = 0; i < count; i++) {
    unsigned v = (isz == 1) ? ((const uint8_t *) idx)[i]
               : (isz == 2) ? ((const uint16_t *) idx)[i]
               : ((const uint32_t *) idx)[i];
    if (v < lo) lo = v;
    if (v > hi) hi = v;
  }
  if (lo) {
    tmp = malloc ((size_t) count * isz);
    for (GLsizei i = 0; i < count; i++) {
      if (isz == 1) ((uint8_t *) tmp)[i] = ((const uint8_t *) idx)[i] - lo;
      else if (isz == 2) ((uint16_t *) tmp)[i] = ((const uint16_t *) idx)[i] - lo;
      else ((uint32_t *) tmp)[i] = ((const uint32_t *) idx)[i] - lo;
    }
    idx = tmp;
  }

  setup_draw (mode, lo, hi - lo + 1);
  /* The element buffer binding belongs to our VAO. */
  REAL(glBindBuffer) (GL_ELEMENT_ARRAY_BUFFER, S.stream_ibo);
  GLsizeiptr bytes = (GLsizeiptr) count * isz;
  if (S.ibo_used + bytes > S.ibo_size) {
    GLsizeiptr sz = S.ibo_size ? S.ibo_size : 1 << 18;
    while (sz < bytes) sz *= 2;
    S.ibo_size = sz;
    glBufferData (GL_ELEMENT_ARRAY_BUFFER, sz, NULL, GL_STREAM_DRAW);
    S.ibo_used = 0;
  }
  GLsizeiptr off = S.ibo_used;
  S.ibo_used += (bytes + 3) & ~3;
  glBufferSubData (GL_ELEMENT_ARRAY_BUFFER, off, bytes, idx);
  REAL(glDrawElements) (mode, count, type, (const void *) (intptr_t) off);
  finish_draw ();
  free (tmp);
}
