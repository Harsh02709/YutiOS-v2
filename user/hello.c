#include "runtime.h"

__attribute__((section(".text.start"))) _Noreturn void _start(void) {
    /* A previous wc launch must not leave readable input. */
    if (request(USER_READ_BYTE, 0) != UINT64_MAX) terminate(1);
    if (request(USER_SEND, 'x') != UINT64_MAX || request(USER_RECEIVE, 0) != UINT64_MAX)
        terminate(1);
    uint64_t ticks = request(USER_TICKS, 0);
    /* The low two bits of CS report the privilege level of this code. */
    unsigned short cs;
    __asm__ volatile("mov %%cs,%0" : "=r"(cs));
    print("Hello from ring ");
    request(USER_PUTCHAR, '0' + (cs & 3));
    print(" at tick ");
    print_number(ticks);
    terminate(0);
}
