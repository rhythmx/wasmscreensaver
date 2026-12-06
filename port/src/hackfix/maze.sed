# maze (SED_maze in the Makefile): on jwxyz upstream draws the walls 2
# pixels wide ("We still get weird aliasing if line-width is 1") and leaves
# the logo's clip mask off on Android.  Lines here are drawn as X does
# (src/jwxyz-mi.c) and clip masks work, so take X11's walls and logo.
s|^\(  XSetLineAttributes (st->dpy, st->gc, 2, LineSolid, CapButt, JoinMiter);\)$|/* port: X11 line width */ /* \1 */|
s|^# ifndef HAVE_ANDROID /\* Clip masks cause the whole screen to be static \*/$|# if 1 /* port: X11 clip mask */|
