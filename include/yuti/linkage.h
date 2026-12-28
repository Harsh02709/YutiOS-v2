#ifndef YUTI_LINKAGE_H
#define YUTI_LINKAGE_H

/* Shared entry points are also called by the kernel and host tests in C. */
#ifdef __cplusplus
#define YUTI_BEGIN_DECLS extern "C" {
#define YUTI_END_DECLS }
#define YUTI_NORETURN [[noreturn]]
#else
#define YUTI_BEGIN_DECLS
#define YUTI_END_DECLS
#define YUTI_NORETURN _Noreturn
#endif

#endif
