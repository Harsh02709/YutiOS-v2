#ifndef YUTI_USER_RUNTIME_H
#define YUTI_USER_RUNTIME_H

#include <stdint.h>
#include <yuti/user.h>

/* Yuti passes the call number in RAX and the argument in RDI.
 * Look for the switch on f->rax in arch/x86_64/program.c. The
 * kernel replaces that saved register with the result before return. */
static inline uint64_t request(uint64_t number, uint64_t value) {
    __asm__ volatile("int $0x80" : "+a"(number) : "D"(value) : "memory", "cc");
    return number;
}

static inline void print(const char *text) {
    while (*text)
        request(USER_PUTCHAR, (unsigned char)*text++);
}

static inline void print_number(uint64_t value) {
    char digits[20];
    unsigned n = 0;
    do {
        digits[n++] = '0' + value % 10;
        value /= 10;
    } while (value);
    while (n) request(USER_PUTCHAR, digits[--n]);
}

static inline _Noreturn void terminate(unsigned status) {
    request(USER_EXIT, status);
    __builtin_trap();
}

#endif
