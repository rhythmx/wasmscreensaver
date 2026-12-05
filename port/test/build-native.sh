#!/bin/sh
# Builds stock upstream hacks for X11, linked with test/native-hooks.c,
# as the reference for the web port.  Upstream is copied, not modified.
#
#   test/build-native.sh substrate rdbomb gears ...
#
# Output: build/native/bin/<hack>.  Needs the X11, Xt, Xft, GL and GLU
# development packages (see .github/workflows/ci.yml).
set -e
cd "$(dirname "$0")/.."
PORT=$(pwd)
NAT=$PORT/build/native
SRC=$NAT/src
UP=$PORT/../upstream/xscreensaver

GL_HACKS=" $(cat Makefile build/hacklist.mk 2>/dev/null | sed -n 's/^HACKS_GL *:= *//p') "

if [ ! -f "$SRC/config.status" ]; then
  rm -rf "$SRC"
  mkdir -p "$NAT"
  cp -a "$UP" "$SRC"
  (cd "$SRC" && ./configure --with-glx --without-gtk --without-motif \
     --without-pam --without-systemd --without-wayland \
     --without-record-animation --without-login-manager --without-gle \
     > "$NAT/configure.log" 2>&1) || true
  [ -f "$SRC/hacks/Makefile" ] || { tail -30 "$NAT/configure.log"; exit 1; }
fi

make -s -C "$SRC/utils" -j8 >/dev/null
make -s -C "$SRC/hacks/images" -j8 >/dev/null
make -s -C "$SRC/hacks" -j8 screenhack.o xlockmore.o fps.o >/dev/null

WRAPS="-Wl,--wrap=ya_rand_init -Wl,--wrap=gettimeofday -Wl,--wrap=time \
 -Wl,--wrap=usleep -Wl,--wrap=screenhack_usleep -Wl,--wrap=load_image_async -Wl,--wrap=load_image_async_simple \
 -Wl,--wrap=xscreensaver_function_table"

HOOK_FLAGS="-g -O2 $(pkg-config --cflags xft) -DSTANDALONE -DHAVE_CONFIG_H -I$SRC -I$SRC/hacks -I$SRC/utils"
gcc $HOOK_FLAGS -c test/native-hooks.c -o "$NAT/hooks.o"
gcc $HOOK_FLAGS -DUSE_GL -c test/native-hooks.c -o "$NAT/hooks-gl.o"

mkdir -p "$NAT/bin"
for h in "$@"; do
  case "$GL_HACKS" in
    *" $h "*) dir=$SRC/hacks/glx; hooks=$NAT/hooks-gl.o ;;
    *)        dir=$SRC/hacks;     hooks=$NAT/hooks.o ;;
  esac
  rm -f "$dir/$h"
  make -s -C "$dir" -j8 "$h" LDFLAGS="$hooks $WRAPS" >/dev/null
  cp --remove-destination "$dir/$h" "$NAT/bin/$h"
  echo "built $NAT/bin/$h"
done
