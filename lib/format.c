#include <stdint.h>
#include <yuti/log.h>

/* Bounded integer formatting. Returns length before truncation, as snprintf. */
size_t vformat(char *out, size_t cap, const char *fmt, va_list args) {
    size_t n = 0;
#define EMIT(c) do { char ch = (c); if (n + 1 < cap) out[n] = ch; n++; } while (0)
    while (*fmt) {
        if (*fmt != '%') {
            EMIT(*fmt++);
            continue;
        }
        fmt++;
        unsigned width = 0;
        if (*fmt == '0') {
            fmt++;
            while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        }
        int len = 0;
        if (*fmt == 'l' || *fmt == 'z') {
            len = 1;
            if (*++fmt == 'l') { len++; fmt++; }
        }
        if (!*fmt) break;
        char code = *fmt++;
        if (code == 's') {
            const char *s = va_arg(args, const char *);
            if (!s) s = "(null)";
            while (*s) EMIT(*s++);
        } else if (code == 'c') {
            EMIT(va_arg(args, int));
        } else if (code == 'u' || code == 'x' || code == 'p' || code == 'd') {
            uint64_t value;
            if (code == 'p') {
                value = (uintptr_t)va_arg(args, void *);
                EMIT('0'); EMIT('x');
            } else if (code == 'd') {
                int64_t d = len == 2 ? va_arg(args, long long) :
                            len == 1 ? va_arg(args, long) : va_arg(args, int);
                /* Negating INT64_MIN would overflow a signed 64-bit value. */
                value = (uint64_t)d;
                if (d < 0) { EMIT('-'); value = 0 - value; }
            } else {
                value = len == 2 ? va_arg(args, unsigned long long) :
                        len == 1 ? va_arg(args, unsigned long) : va_arg(args, unsigned);
            }
            unsigned base = (code == 'x' || code == 'p') ? 16 : 10;
            char digits[20];
            unsigned count = 0;
            do {
                digits[count++] = "0123456789abcdef"[value % base];
                value /= base;
            } while (value);
            while (width > count) { EMIT('0'); width--; }
            while (count) EMIT(digits[--count]);
        } else {
            EMIT(code);
        }
    }
#undef EMIT
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return n;
}

size_t format(char *out, size_t cap, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    size_t n = vformat(out, cap, fmt, args);
    va_end(args);
    return n;
}
