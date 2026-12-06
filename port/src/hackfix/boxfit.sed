# boxfit: a box's border colour is colors[(fill_color + ncolors/2) %
# ncolors], with fill_color a pixel value, so it depends on the pixel
# format: X11 TrueColor pixels are 0x00RRGGBB, the web port's jwxyz ones
# 0xFFBBGGRR (an RGBA visual).  Index with the pixel as X11 has it
# (x11_pixel(), src/hackfix/x11-pixel.h).
s|(b->fill_color + st->ncolors/2)|(x11_pixel (st->dpy, b->fill_color) + st->ncolors/2)|
