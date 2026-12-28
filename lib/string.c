#include <stdint.h>
#include <string.h>

void *memset(void *dst, int value, size_t n) {
    unsigned char *p = dst;
    while (n--) *p++ = (unsigned char)value;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *out = dst;
    const unsigned char *in = src;
    while (n--) *out++ = *in++;
    return dst;
}

/* Insert a character at the start of a line and every existing
 * byte must move one place right. Copy backwards to avoid reading
 * the byte just written on the previous iteration. */
void *memmove(void *dst, const void *src, size_t n) {
    if ((uintptr_t)dst <= (uintptr_t)src) return memcpy(dst, src, n);
    unsigned char *out = dst;
    const unsigned char *in = src;
    while (n) {
        --n;
        out[n] = in[n];
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *x = a, *y = b;
    for (size_t i = 0; i < n; i++)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

size_t strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && *a == *b) {
        a++;
        b++;
        n--;
    }
    return n ? (unsigned char)*a - (unsigned char)*b : 0;
}

int strcmp(const char *a, const char *b) {
    return strncmp(a, b, SIZE_MAX);
}

char *strcpy(char *dst, const char *src) {
    return memcpy(dst, src, strlen(src) + 1);
}

char *strchr(const char *s, int c) {
    do {
        if (*s == (char)c) return (char *)s;
    } while (*s++);
    return NULL;
}

char *strstr(const char *s, const char *needle) {
    size_t n = strlen(needle);
    if (!n) return (char *)s;
    for (; *s; s++)
        if (!strncmp(s, needle, n)) return (char *)s;
    return NULL;
}
