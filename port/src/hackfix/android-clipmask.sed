# Used by ANDROID_CLIPMASK_HACKS in the Makefile: upstream turns clip masks
# off on Android ("Clip masks cause the whole screen to be static"), so
# masked sprites get drawn as solid rectangles there.  Clip masks work in
# the web port; take the X11 side.  Lines keep their numbers.
s|^\([[:space:]]*#[[:space:]]*\)ifndef[[:space:]]\{1,\}HAVE_ANDROID\([[:space:]]*/\* Clip masks cause the whole screen to be static \*/\)$|\1if 1 /* port: X11 clip masks */\2|
s|^\([[:space:]]*#[[:space:]]*\)ifdef[[:space:]]\{1,\}HAVE_ANDROID\([[:space:]]*/\* Clip masks cause the whole screen to be static \*/\)$|\1if 0 /* port: X11 clip masks */\2|
