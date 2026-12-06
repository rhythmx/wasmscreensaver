# X server "mi" rasterizers

These files are copied unmodified from xorg-server 21.1.12, directory `mi/`
(`miwideline.c` and the arc, dash and zero-width line code). The port
uses them so that X11 hacks get the same line and arc pixels as a real X
server. See "X11 lines and arcs" in `port/README.md` for how they are
wired in.

`shim/` holds small stand-in headers for the X server internals these
files include. They are port code, not copies.

License: the MIT/X11-style licenses in each file's header (The Open Group,
Digital Equipment Corporation and others). They allow use, copying,
modification and distribution, provided the copyright and permission
notices are kept, as they are here.
