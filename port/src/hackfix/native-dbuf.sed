# Used by NATIVE_DBUF_HACKS in the Makefile: take the native X11 side of
# upstream's "#ifdef HAVE_JWXYZ /* Don't second-guess Quartz's
# double-buffering */" blocks.  Lines keep their numbers.
s|^\([[:space:]]*#[[:space:]]*\)ifdef[[:space:]]\{1,\}HAVE_JWXYZ\([[:space:]]*/\* Don't second-guess Quartz's double-buffering \*/\)|\1if 0 /* port: native X11 path */\2|
s|^\([[:space:]]*#[[:space:]]*\)ifndef[[:space:]]\{1,\}HAVE_JWXYZ\([[:space:]]*/\* Don't second-guess Quartz's double-buffering \*/\)|\1if 1 /* port: native X11 path */\2|
