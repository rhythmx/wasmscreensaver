/* qsort as glibc's: stable.
 *
 * glibc's qsort is a merge sort (it falls back to an unstable sort only if
 * it can't allocate a buffer), so elements that compare equal keep their
 * order, and the native hacks we compare against depend on that whether
 * they mean to or not.  Emscripten's libc (musl) qsort is a smoothsort,
 * which reorders equal elements: abstractile sorts its tiles by a drawing
 * order full of ties, so some overlapping tiles came out on top of others
 * than natively.  Every qsort call is routed here (--wrap=qsort in the
 * Makefile).  Any stable sort gives the same result as glibc's for a
 * consistent comparison function.
 */

#include <stdlib.h>
#include <string.h>

typedef int (*cmp_fn) (const void *, const void *);

static void
merge_sort (char *a, char *tmp, size_t n, size_t size, cmp_fn cmp)
{
  if (n < 2) return;
  if (n < 8) {                          /* insertion sort, also stable */
    for (size_t i = 1; i < n; i++) {
      size_t j = i;
      memcpy (tmp, a + i * size, size);
      while (j > 0 && cmp (a + (j - 1) * size, tmp) > 0) {
        memcpy (a + j * size, a + (j - 1) * size, size);
        j--;
      }
      memcpy (a + j * size, tmp, size);
    }
    return;
  }
  size_t h = n / 2;
  merge_sort (a, tmp, h, size, cmp);
  merge_sort (a + h * size, tmp, n - h, size, cmp);
  if (cmp (a + (h - 1) * size, a + h * size) <= 0)
    return;                             /* already in order */
  memcpy (tmp, a, h * size);
  char *l = tmp, *le = tmp + h * size;
  char *r = a + h * size, *re = a + n * size;
  char *o = a;
  while (l < le && r < re) {
    if (cmp (r, l) < 0) { memcpy (o, r, size); r += size; }
    else                { memcpy (o, l, size); l += size; }
    o += size;
  }
  memcpy (o, l, le - l);                /* the rest of r is in place */
}

void __real_qsort (void *, size_t, size_t, cmp_fn);

void
__wrap_qsort (void *base, size_t n, size_t size, cmp_fn cmp)
{
  if (n < 2 || !size) return;
  /* Half the array for merging, at least one element for insertion. */
  char *tmp = malloc (((n + 1) / 2 + 1) * size);
  if (!tmp) {
    __real_qsort (base, n, size, cmp);
    return;
  }
  merge_sort (base, tmp, n, size, cmp);
  free (tmp);
}
