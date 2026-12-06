# Build xscreensaver hacks for the browser with Emscripten.
#
# Every hack becomes its own <name>.js + <name>.wasm pair in $(OUT).
# The shared runtime (jwxyz, utils, fps, ...) is compiled once into
# libxss.a and linked into each hack.  As on Android, the shared code is
# always compiled with -DUSE_GL; only the hack's own source differs.
#
#   make                 build all hacks in HACKS
#   make substrate       build one hack
#   make clean
#
# Upstream source in ../upstream/xscreensaver is used read-only.

UP      := ../upstream/xscreensaver
OUT     ?= web/hacks
OBJ     ?= build/obj

CC      := emcc
AR      := emar

# The hack list and each hack's extra sources come from upstream's
# Makefile.in link rules (tools/gen-hacklist.py), minus tools/skip-hacks.txt.
# `make HACKS="a b"` builds a subset.
HACKLIST := build/hacklist.mk
-include $(HACKLIST)
HACKS     ?= $(HACKS_X11) $(HACKS_GL)


# Bundled images: hacks include "images/gen/NAME_png.h", generated from
# hacks/images/NAME.png by upstream's bin2c.  We generate them under build/.
GEN     := build/gen
# Some live in subdirectories (images/bubbles/...), but all go to gen/.
# GL hacks include "../images/gen/...", hence -I$(GEN)/glx.
IMAGES  := $(shell find $(UP)/hacks/images -name '*.png')
GEN_HDRS := $(foreach p,$(IMAGES),$(GEN)/images/gen/$(notdir $(p:.png=))_png.h) \
            $(GEN)/m6502.h $(GEN)/molecules.h

DEBUG   ?= 0
ifeq ($(DEBUG),1)
OPT     := -O0 -g
LDOPT   := -O0 -g -sASSERTIONS=2
else
OPT     := -O2
LDOPT   := -O2
endif

# We present ourselves to upstream as a mobile (Android-like) jwxyz target:
# the shared code then takes the same paths it does on Android, and
# port/src/jwxyz-web.c stands in for jwxyz/jwxyz-android.c.
# HAVE_GLSL and HAVE_GLES3, as on Android: the context is WebGL 2 (GLES 3),
# so the hacks with their own GLSL shaders (klein, hypertorus, romanboy,
# hopffibration, ... via glsl-utils.c) use them, next to our GLES 1
# emulation; texfont.c uses shaders only in hacks that set prefersGLSL.
DEFS := \
  -DSTANDALONE=1 \
  -DJWXYZ_GL=1 \
  -DJWXYZ_IMAGE=1 \
  -DGETTIMEOFDAY_TWO_ARGS=1 \
  -DHAVE_GETTIMEOFDAY=1 \
  -DHAVE_ANDROID=1 \
  -DHAVE_WEB=1 \
  -DHAVE_GL=1 \
  -DHAVE_GLES3=1 \
  -DHAVE_GLSL=1 \
  -DHAVE_GLBINDTEXTURE=1 \
  -DHAVE_INTTYPES_H=1 \
  -DHAVE_JWXYZ=1 \
  -DHAVE_JWZGLES=1 \
  -DHAVE_UNAME=1 \
  -DHAVE_UNISTD_H=1 \
  -DHAVE_XUTF8DRAWSTRING=1

INCS := \
  -Iinclude \
  -Isrc \
  -Ithird_party \
  -I$(GEN) \
  -I$(GEN)/glx \
  -I$(UP) \
  -I$(UP)/utils \
  -I$(UP)/jwxyz \
  -I$(UP)/hacks \
  -I$(UP)/hacks/glx

# Upstream is not warning-clean under clang; keep the noise down so real
# problems in port/ code stand out.
WARN := -Wall -Wno-unused-variable -Wno-unused-but-set-variable \
        -Wno-unused-function -Wno-int-conversion \
        -Wno-incompatible-pointer-types -Wno-deprecated-non-prototype \
        -Wno-pointer-sign -Wno-missing-braces -Wno-unused-const-variable \
        -Wno-string-plus-int -Wno-parentheses -Wno-unknown-pragmas

CFLAGS := -std=gnu99 -D_GNU_SOURCE -include src/web-prelude.h $(OPT) $(WARN) $(DEFS) $(INCS)

# Lines and arcs as the X server draws them (src/jwxyz-mi.c): the X
# server's own rasterizers, from xorg-server 21.1.12, unmodified, built
# against stand-ins for its headers.
MI_DIR := third_party/xserver-mi
MI_SRC := src/mi-glue.c \
  $(addprefix $(MI_DIR)/,miwideline.c miarc.c mifillarc.c mizerarc.c \
    mizerline.c mizerclip.c midash.c)

# Shared runtime, same list as android/xscreensaver/jni/Android.mk minus
# the Android host and the network/thread bits that make no sense here.
COMMON_SRC := \
  src/jwxyz-web.c \
  src/gles1-webgl2.c \
  src/jwxyz-gl-fixes.c \
  src/jwxyz-mi.c \
  $(MI_SRC) \
  src/jwzgles-fixes.c \
  src/xft-fixes.c \
  src/stable-qsort.c \
  $(UP)/android/screenhack-android.c \
  $(UP)/jwxyz/jwxyz-common.c \
  $(UP)/jwxyz/jwxyz-gl.c \
  $(UP)/jwxyz/jwxyz-image.c \
  $(UP)/jwxyz/jwxyz-timers.c \
  $(UP)/jwxyz/jwzgles.c \
  $(UP)/utils/aligned_malloc.c \
  $(UP)/utils/colorbars.c \
  $(UP)/utils/colors.c \
  $(UP)/utils/doubletime.c \
  $(UP)/utils/easing.c \
  $(UP)/utils/erase.c \
  $(UP)/utils/font-retry.c \
  $(UP)/utils/grabclient.c \
  $(UP)/utils/hsv.c \
  $(UP)/utils/logo.c \
  $(UP)/utils/minixpm.c \
  $(UP)/utils/pow2.c \
  $(UP)/utils/resources.c \
  $(UP)/utils/spline.c \
  $(UP)/utils/textclient-mobile.c \
  $(UP)/utils/thread_util.c \
  $(UP)/utils/usleep.c \
  $(UP)/utils/utf8wc.c \
  $(UP)/utils/xft.c \
  $(UP)/utils/xftwrap.c \
  $(UP)/utils/xshm.c \
  $(UP)/utils/yarandom.c \
  $(UP)/hacks/fps.c \
  $(UP)/hacks/ximage-loader.c \
  $(UP)/hacks/xlockmore.c

GL_COMMON_SRC := \
  $(UP)/hacks/glx/fps-gl.c \
  $(UP)/hacks/glx/gllist.c \
  $(UP)/hacks/glx/glsl-utils.c \
  $(UP)/hacks/glx/triangle.c \
  src/gltrackball.c \
  $(UP)/hacks/glx/quaternion.c \
  $(UP)/hacks/glx/grab-ximage.c \
  $(UP)/hacks/glx/rotator.c \
  $(UP)/hacks/glx/sphere.c \
  src/texfont.c \
  $(UP)/hacks/glx/trackball.c \
  $(UP)/hacks/glx/tube.c

objname = $(OBJ)/$(1)/$(subst /,_,$(subst $(UP)/,,$(2:.c=.o)))

LIB_OBJS := $(foreach s,$(COMMON_SRC) $(GL_COMMON_SRC),$(call objname,lib,$(s)))

define compile_rule
$(call objname,lib,$(1)): $(1) $(wildcard src/*.h) Makefile | $(OBJ)/lib
	$$(CC) $$(CFLAGS) -DUSE_GL -c $$< -o $$@
endef
$(foreach s,$(COMMON_SRC) $(GL_COMMON_SRC),$(eval $(call compile_rule,$(s))))

$(foreach s,$(MI_SRC),$(call objname,lib,$(s))): \
  CFLAGS := -I$(MI_DIR)/shim -I$(MI_DIR) $(CFLAGS)
$(foreach s,$(MI_SRC),$(call objname,lib,$(s))): $(wildcard $(MI_DIR)/*.h $(MI_DIR)/shim/*.h)

$(OBJ)/lib $(OBJ)/hacks $(OUT):
	mkdir -p $@

$(OBJ)/libxss.a: $(LIB_OBJS)
	$(AR) rcs $@.tmp $^ && mv -f $@.tmp $@

# WebGL calls that src/gles1-webgl2.c intercepts to provide GLES 1
# fixed-function behavior on WebGL 2 (see the comment at the top of it).
WRAPPED_GL := glEnable glDisable glIsEnabled glDrawArrays glDrawElements \
  glGetIntegerv glGetFloatv glGetBooleanv glGetString \
  glTexImage2D glTexSubImage2D glCopyTexImage2D glCopyTexSubImage2D \
  glTexParameteri glTexParameterf glTexParameteriv glTexParameterfv \
  glBindTexture glActiveTexture glDeleteTextures glHint glBindBuffer \
  glUseProgram glBindVertexArray glBlitFramebuffer glLineWidth glPixelStorei

comma := ,
empty :=
space := $(empty) $(empty)

# Keep every address (static data, stack, heap) at or above 64 KiB.
# jwzgles.c tells a client-memory array pointer from a VBO offset by
# magnitude: values below 0xFFFF are taken to be buffer offsets, and
# glEndList's optimize_arrays()/copy_array_data() abort with "buffer data
# not a pointer".  On a real OS page 0 is unmapped so this holds, but
# wasm's linear memory starts at 0 and Emscripten puts static data at
# 1024 by default -- right where gllist.c models (bouncingcow, floppy, ...)
# land.  With GLOBAL_BASE at 64 KiB and the stack after the data (wasm-ld
# would otherwise put the stack first in -O0 builds, growing down to 0),
# nothing valid is ever below 0x10000.
GLOBAL_BASE := 65536

# Emscripten's default 64 KiB stack is far below the 8 MB native hacks
# assume; wasm has no guard page, so an overflow silently tramples static
# data (worldpieces' country triangulation did, crashing the renderer).
STACK_SIZE := 1MB

# Link flags shared by every hack module.
#  - MODULARIZE: each hack is a factory function, so several can coexist
#    on one page and the loader can instantiate them on demand.
# Upstream jwzgles.c functions fixed by src/jwzgles-fixes.c.
# Upstream utils/xft.c functions fixed by src/xft-fixes.c.
XFT_WRAPS := XftNameParse

JWZGLES_WRAPS := jwzgles_glBegin jwzgles_glEnd jwzgles_glNewList \
  jwzgles_glEndList jwzgles_glMaterialfv jwzgles_make_current \
  jwzgles_glColorMaterial jwzgles_glTexGenfv jwzgles_glTexGeni \
  jwzgles_glEnable jwzgles_glDisable jwzgles_glTexParameterf \
  jwzgles_glTexParameteri jwzgles_glCallList

LDFLAGS := $(LDOPT) \
  -sMODULARIZE=1 \
  -sEXPORT_ES6=1 \
  -sENVIRONMENT=web \
  -sALLOW_MEMORY_GROWTH=1 \
  -sMIN_WEBGL_VERSION=2 \
  -sMAX_WEBGL_VERSION=2 \
  -sFILESYSTEM=0 \
  -sGLOBAL_BASE=$(GLOBAL_BASE) -Wl,--no-stack-first -sSTACK_SIZE=$(STACK_SIZE) \
  -Wl,--wrap=ya_rand_init -Wl,--wrap=qsort \
  -Wl,--wrap=gettimeofday -Wl,--wrap=time -Wl,--wrap=usleep \
  -Wl,--wrap=screenhack_usleep -Wl,--wrap=jwxyz_draw_string \
  -Wl,--wrap=init_GL \
  -Wl,$(subst $(space),$(comma),$(foreach f,$(WRAPPED_GL),--wrap=$(f))) \
  -Wl,$(subst $(space),$(comma),$(foreach f,$(JWZGLES_WRAPS) $(XFT_WRAPS),--wrap=$(f))) \
  -sEXPORTED_FUNCTIONS=_xss_start,_xss_frame,_xss_resize,_xss_stop,_xss_event,_xss_name,_xss_defaults,_xss_test_clock,_malloc,_free \
  -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8 \
  --js-library src/library_xss.js

# Per-hack workarounds for upstream bugs that only bite in wasm, forced in
# with -include so upstream stays untouched.  See src/hackfix/.
CFLAGS_jigsaw := -include src/hackfix/jigsaw.h
CFLAGS_timetunnel := -include src/hackfix/timetunnel.h
CFLAGS_sonar := -include src/hackfix/sonar.h
CFLAGS_binaryring := -include src/hackfix/pixel-float.h
CFLAGS_binaryhorizon := -include src/hackfix/pixel-float.h
CFLAGS_cynosure := -include src/hackfix/x11-path.h
CFLAGS_fireworkx := -include src/hackfix/fireworkx.h
CFLAGS_greynetic := -include src/hackfix/greynetic.h
CFLAGS_filmleader := -include src/hackfix/analogtv-desktop.h
CFLAGS_boxfit := -include src/hackfix/x11-pixel.h
# GL hacks whose HAVE_MOBILE code only changes the scene's scale or detail
# for phones; they take their desktop paths (see src/hackfix/desktop.h).
DESKTOP_LAYOUT_HACKS := cage carousel circuit cube21 deepstars dymaxionmap \
  esper glcells glplanet lament maze3d molecule moebius photopile \
  raverhoop splitflap splodesic stairs starwars stonerview tangram \
  unknownpleasures vigilance worldpieces
$(foreach h,$(DESKTOP_LAYOUT_HACKS),\
  $(eval CFLAGS_$(h) += -include src/hackfix/desktop.h))
# GL hacks that skip sphere-mapped textures under HAVE_JWZGLES.
TEXGEN_HACKS := blocktube flyingtoasters
$(foreach h,$(TEXGEN_HACKS),\
  $(eval CFLAGS_$(h) += -include src/hackfix/texgen.h))

# Some jwxyz-only code in upstream hacks works around problems the web port
# doesn't have, and makes them differ from X11.  For a hack with SED_<name>
# set, the source is compiled from a copy under build/ edited by those sed
# scripts (src/hackfix/*.sed); line numbers are kept.
#
# native-dbuf.sed takes the native X11 path where upstream marks a jwxyz-only
# one with "Don't second-guess Quartz's double-buffering": jwxyz on macOS
# and iOS double-buffers the window, so those hacks skip their own double
# buffering and clear the window every frame.  The web host keeps the
# window's contents between frames, as X11 does, and the jwxyz-only code
# loses drawing there (hypercube and lisa redraw only what moved after
# clearing everything; nerverot erases each new frame's lines as it draws
# them).
NATIVE_DBUF_HACKS := hypercube lisa nerverot hyperball flag
$(foreach h,$(NATIVE_DBUF_HACKS),$(eval SED_$(h) += src/hackfix/native-dbuf.sed))
# android-clipmask.sed: upstream turns clip masks off on Android; they work
# here, and without them sprites are drawn as solid rectangles.
ANDROID_CLIPMASK_HACKS := maze noseguy
$(foreach h,$(ANDROID_CLIPMASK_HACKS),$(eval SED_$(h) += src/hackfix/android-clipmask.sed))
# One-off edits, explained in each script.
SED_maze += src/hackfix/maze.sed
SED_t3d += src/hackfix/t3d.sed
SED_greynetic += src/hackfix/greynetic.sed
SED_flag += src/hackfix/flag.sed
SED_boxfit += src/hackfix/boxfit.sed

define sed_rule
$(OBJ)/patched/$(1).c: $(UP)/hacks/$(1).c $(SED_$(1))
	@mkdir -p $$(dir $$@)
	{ echo '#line 1 "$$<"'; sed $(foreach f,$(SED_$(1)),-f $(f)) $$<; } > $$@.tmp && mv -f $$@.tmp $$@
endef
$(foreach h,$(HACKS_X11),$(if $(SED_$(h)),$(eval $(call sed_rule,$(h)))))

# One module per hack: the hack's source(s) + hack-entry.c + libxss.a.
#   $(1) name  $(2) main source  $(3) extra cflags
define hack_rule
$(1): $(OUT)/$(1).js
$(1)_OBJS := $(OBJ)/hacks/$(1)-entry.o \
  $(foreach s,$(2) $(EXTRA_SRC_$(1)),$(OBJ)/hacks/$(1)__$(notdir $(s:.c=.o)))
$(foreach s,$(2) $(EXTRA_SRC_$(1)),
$(OBJ)/hacks/$(1)__$(notdir $(s:.c=.o)): $(s) $(GEN_HDRS) $(filter src/hackfix/%.h,$(CFLAGS_$(1))) | $(OBJ)/hacks
	$$(CC) $$(CFLAGS) $(3) $$(CFLAGS_$(1)) -c $$< -o $$@
)
$(OBJ)/hacks/$(1)-entry.o: src/hack-entry.c | $(OBJ)/hacks
	$$(CC) $$(CFLAGS) $(3) -DXSS_HACK=$(1) -c $$< -o $$@
$(OUT)/$(1).js: $$($(1)_OBJS) $(OBJ)/libxss.a src/library_xss.js | $(OUT)
	$$(CC) $$(LDFLAGS) -o $$@ $$($(1)_OBJS) $(OBJ)/libxss.a
endef
$(foreach h,$(HACKS_X11),$(eval $(call hack_rule,$(h),$(if $(SED_$(h)),$(OBJ)/patched/$(h).c,$(UP)/hacks/$(h).c),)))
$(foreach h,$(HACKS_GL),$(eval $(call hack_rule,$(h),$(UP)/hacks/glx/$(h).c,-DUSE_GL)))

$(HACKLIST): tools/gen-hacklist.py tools/skip-hacks.txt Makefile \
             $(UP)/hacks/Makefile.in $(UP)/hacks/glx/Makefile.in
	@mkdir -p $(dir $@)
	python3 tools/gen-hacklist.py --up $(UP) \
	  --common "$(COMMON_SRC) $(GL_COMMON_SRC)" \
	  --skip tools/skip-hacks.txt -o $@

define png_rule
$(GEN)/images/gen/$(notdir $(1:.png=))_png.h: $(1)
	@mkdir -p $$(dir $$@) $(GEN)/glx
	$(UP)/utils/bin2c $$< $$@
endef
$(foreach p,$(IMAGES),$(eval $(call png_rule,$(p))))

# Text assets that upstream turns into headers with shell scripts.
$(GEN)/m6502.h: $(wildcard $(UP)/hacks/images/m6502/*.asm)
	@mkdir -p $(dir $@)
	UTILS_SRC=$(abspath $(UP)/utils) sh $(UP)/hacks/m6502.sh $(abspath $@) $^
$(GEN)/molecules.h: $(wildcard $(UP)/hacks/images/molecules/*.pdb)
	@mkdir -p $(dir $@)
	UTILS_SRC=$(abspath $(UP)/utils) sh $(UP)/hacks/glx/molecules.sh $(abspath $@) $^

all: $(HACKS) $(OUT)/hacks.json

# Manifest for the loader and settings UI: names, descriptions and the
# option definitions from upstream's hacks/config/*.xml.
$(OUT)/hacks.json: tools/gen-manifest.py Makefile | $(OUT)
	python3 tools/gen-manifest.py --config $(UP)/hacks/config \
	  --x11 "$(HACKS_X11)" --gl "$(HACKS_GL)" -o $@

clean:
	rm -rf build web/hacks

.PHONY: all clean $(HACKS)
.DEFAULT_GOAL := all
