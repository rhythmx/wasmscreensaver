/* Shim so upstream code that includes <android/log.h> under HAVE_ANDROID
   builds for the web target.  Logging goes to the browser console via
   stdout/stderr. */
#ifndef WASMSS_ANDROID_LOG_H
#define WASMSS_ANDROID_LOG_H
#include <stdio.h>
#include <stdarg.h>
enum { ANDROID_LOG_INFO = 4, ANDROID_LOG_WARN = 5, ANDROID_LOG_ERROR = 6 };
static inline int __android_log_vprint (int prio, const char *tag,
                                        const char *fmt, va_list ap)
{
  FILE *f = prio >= ANDROID_LOG_ERROR ? stderr : stdout;
  fprintf (f, "%s: ", tag);
  int r = vfprintf (f, fmt, ap);
  fputc ('\n', f);
  return r;
}
static inline int __android_log_print (int prio, const char *tag,
                                       const char *fmt, ...)
{
  va_list ap; va_start (ap, fmt);
  int r = __android_log_vprint (prio, tag, fmt, ap);
  va_end (ap);
  return r;
}
static inline int __android_log_write (int prio, const char *tag,
                                       const char *msg)
{
  return __android_log_print (prio, tag, "%s", msg);
}
#endif
