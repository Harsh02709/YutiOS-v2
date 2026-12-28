#ifndef YUTI_STRING_H
#define YUTI_STRING_H
#include <stddef.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* The freestanding kernel links these routines from lib/string.c.
 * Use memmove when editing a buffer in place and the ranges overlap.
 * String functions expect a terminating zero within the source buffer. */
void *memset(void *, int, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
char *strchr(const char *, int);
char *strstr(const char *, const char *);
YUTI_END_DECLS

#endif
