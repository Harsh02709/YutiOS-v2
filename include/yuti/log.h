#ifndef YUTI_LOG_H
#define YUTI_LOG_H
#include <stdarg.h>
#include <stddef.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* COM1 works before graphics or the heap. A boot trace can therefore
 * distinguish a missing display from a kernel that never reached C. */
void serial_init(void);
void klog(const char *level, const char *fmt, ...) __attribute__((format(printf,2,3)));
YUTI_NORETURN void panic(const char *fmt, ...) __attribute__((format(printf,1,2)));
/* Both formatters report the length before truncation, excluding the NUL.
 * A return value >= cap means the whole string did not fit. */
size_t vformat(char *out, size_t cap, const char *fmt, va_list args);
size_t format(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf,3,4)));
YUTI_END_DECLS

#endif
