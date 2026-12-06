# flag: under HAVE_JWXYZ upstream ignores the bitmap resource ("always use
# default"), since iOS/macOS can't load XBM files.  Honour it as X11 does,
# so test/hacks.json can ask both sides for the built-in bitmap instead of
# text, which is drawn in the "fixed" font and so differs from X's.
s|^#ifdef HAVE_JWXYZ  /\* always use default \*/|#if 0 /* port: native X11 path; always use default */|
