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

HACKS_X11 := substrate
HACKS_GL  :=
HACKS     := $(HACKS_X11) $(HACKS_GL)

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
DEFS := \
  -DSTANDALONE=1 \
  -DJWXYZ_GL=1 \
  -DJWXYZ_IMAGE=1 \
  -DGETTIMEOFDAY_TWO_ARGS=1 \
  -DHAVE_ANDROID=1 \
  -DHAVE_WEB=1 \
  -DHAVE_GL=1 \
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

# Shared runtime, same list as android/xscreensaver/jni/Android.mk minus
# the Android host and the network/thread bits that make no sense here.
COMMON_SRC := \
  src/jwxyz-web.c \
  $(UP)/android/screenhack-android.c \
  $(UP)/jwxyz/jwxyz-common.c \
  $(UP)/jwxyz/jwxyz-gl.c \
  $(UP)/jwxyz/jwxyz-image.c \
  $(UP)/jwxyz/jwxyz-timers.c \
  $(UP)/jwxyz/jwzgles.c \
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
  $(UP)/hacks/glx/gltrackball.c \
  $(UP)/hacks/glx/grab-ximage.c \
  $(UP)/hacks/glx/rotator.c \
  $(UP)/hacks/glx/sphere.c \
  $(UP)/hacks/glx/texfont.c \
  $(UP)/hacks/glx/trackball.c \
  $(UP)/hacks/glx/tube.c

objname = $(OBJ)/$(1)/$(subst /,_,$(subst $(UP)/,,$(2:.c=.o)))

LIB_OBJS := $(foreach s,$(COMMON_SRC) $(GL_COMMON_SRC),$(call objname,lib,$(s)))

define compile_rule
$(call objname,lib,$(1)): $(1) $(wildcard src/*.h) | $(OBJ)/lib
	$$(CC) $$(CFLAGS) -DUSE_GL -c $$< -o $$@
endef
$(foreach s,$(COMMON_SRC) $(GL_COMMON_SRC),$(eval $(call compile_rule,$(s))))

$(OBJ)/lib $(OBJ)/hacks $(OUT):
	mkdir -p $@

$(OBJ)/libxss.a: $(LIB_OBJS)
	$(AR) rcs $@.tmp $^ && mv -f $@.tmp $@

# Link flags shared by every hack module.
#  - MODULARIZE: each hack is a factory function, so several can coexist
#    on one page and the loader can instantiate them on demand.
#  - LEGACY_GL_EMULATION: GLES 1 fixed-function calls from jwxyz-gl.c
#    (and jwzgles.c for GL hacks) are emulated on top of WebGL.
LDFLAGS := $(LDOPT) \
  -sMODULARIZE=1 \
  -sEXPORT_ES6=1 \
  -sENVIRONMENT=web \
  -sALLOW_MEMORY_GROWTH=1 \
  -sLEGACY_GL_EMULATION=1 \
  -sGL_UNSAFE_OPTS=0 \
  -sMIN_WEBGL_VERSION=2 \
  -sMAX_WEBGL_VERSION=2 \
  -sFILESYSTEM=0 \
  -Wl,--wrap=ya_rand_init \
  -sEXPORTED_FUNCTIONS=_xss_start,_xss_frame,_xss_resize,_xss_stop,_xss_event,_xss_name,_xss_defaults,_malloc,_free \
  -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8 \
  --js-library src/library_xss.js

hackname = $(notdir $(basename $(1)))

define hack_rule
$(1): $(OUT)/$(1).js
$(OBJ)/hacks/$(1).o: $(2) | $(OBJ)/hacks
	$$(CC) $$(CFLAGS) $(3) -c $$< -o $$@
$(OBJ)/hacks/$(1)-entry.o: src/hack-entry.c | $(OBJ)/hacks
	$$(CC) $$(CFLAGS) $(3) -DXSS_HACK=$(1) -c $$< -o $$@
$(OUT)/$(1).js: $(OBJ)/hacks/$(1).o $(OBJ)/hacks/$(1)-entry.o $(4) src/library_xss.js | $(OUT)
	$$(CC) $$(LDFLAGS) -o $$@ $(OBJ)/hacks/$(1).o $(OBJ)/hacks/$(1)-entry.o $(4)
endef
$(foreach h,$(HACKS_X11),$(eval $(call hack_rule,$(h),$(UP)/hacks/$(h).c,,$(OBJ)/libxss.a)))
$(foreach h,$(HACKS_GL),$(eval $(call hack_rule,$(h),$(UP)/hacks/glx/$(h).c,-DUSE_GL,$(OBJ)/libxss.a)))

all: $(HACKS) $(OUT)/hacks.json

$(OUT)/hacks.json: Makefile | $(OUT)
	echo '$(HACKS)' | tr ' ' '\n' | sed '/^$$/d' | \
	  awk 'BEGIN{printf "["} NR>1{printf ","} {printf "\"%s\"",$$0} END{print "]"}' > $@

clean:
	rm -rf build web/hacks

.PHONY: all clean $(HACKS)
.DEFAULT_GOAL := all
