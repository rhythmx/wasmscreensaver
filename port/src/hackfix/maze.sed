# maze (SED_maze in the Makefile): on jwxyz upstream draws the walls 2
# pixels wide ("We still get weird aliasing if line-width is 1").  Lines
# here are drawn as X does (src/jwxyz-mi.c), so take X11's walls.
s|^\(  XSetLineAttributes (st->dpy, st->gc, 2, LineSolid, CapButt, JoinMiter);\)$|/* port: X11 line width */ /* \1 */|
