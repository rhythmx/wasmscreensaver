/* Forced into the hacks listed in DESKTOP_HACKS (Makefile).

   We build as Android (-DHAVE_ANDROID), so screenhackI.h defines
   HAVE_MOBILE, and many GL hacks then take their phone/tablet branches:
   splitflap and vigilance zoom in ("s *= 2", "glScalef (0.6...)"),
   splodesic drops a subdivision level, molecule halves its labels,
   starwars stops letterboxing, unknownpleasures fattens lines, ...  A
   browser canvas is sized in CSS pixels like a desktop window, and the
   desktop look is the reference, so these hacks are compiled as desktop
   hacks: screenhackI.h is pulled in first (it is include-guarded) and
   HAVE_MOBILE is dropped before the hack's own code sees it.

   The shared runtime (libxss) is unaffected and keeps HAVE_MOBILE.  Only
   list hacks whose HAVE_MOBILE branches are purely cosmetic: some guard
   file or network access on desktop (molecule's and sonar's LOAD_FILES,
   which work here only because no files are configured). */
#include "screenhackI.h"
#undef HAVE_MOBILE
