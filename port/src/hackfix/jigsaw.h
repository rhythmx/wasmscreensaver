/* Forced into jigsaw.c (CFLAGS_jigsaw in the Makefile).

   Without GLU tesselation (as on Android and here), draw_piece() fills a
   buffer of n_points * 4 * 3 * 3 floats, but make_piece_eighth() writes up
   to n_points/2 + 2 triangles for each of the 8 eighths, i.e. about 160
   floats more.  Natively that path is never compiled; on Android it
   happens to land in malloc slack.  Here it corrupts the heap, so pad
   this file's allocations. */
#include <stdlib.h>
static inline void *xss_jigsaw_malloc (size_t n) { return malloc (n + 4096); }
#define malloc(n) xss_jigsaw_malloc (n)
