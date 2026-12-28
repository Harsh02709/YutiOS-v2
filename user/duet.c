#include "runtime.h"

__attribute__((section(".text.start"))) _Noreturn void _start(void) {
    /* run duet launches this image twice. A single input byte tells the
     * copies apart even though both begin at the same virtual address. */
    uint64_t role = request(USER_READ_BYTE, 0);
    if ((role != 'A' && role != 'B') || request(USER_READ_BYTE, 1) != UINT64_MAX)
        terminate(1);

    /* Both copies use the same virtual stack addresses. Read a role-specific
     * canary on every iteration so the sum cannot be folded to a constant. */
    volatile uint64_t guard[] = {role, ~role};
    enum { STEPS = 2048 };
    uint64_t slices = 0;
    do {
        uint64_t sum = 0;
        for (unsigned i = 1; i <= STEPS; ++i) sum += i * guard[0];
        if (sum != role * STEPS * (STEPS + 1) / 2) terminate(1);

        /* This call only samples the count. Only the timer rotates tasks. */
        uint64_t now = request(USER_SLICES, 0);
        if (now == UINT64_MAX || now < slices || guard[0] != role || guard[1] != ~role)
            terminate(1);
        slices = now;
    } while (slices < 4);

    unsigned short cs;
    __asm__ volatile("mov %%cs,%0" : "=r"(cs));
    if ((cs & 3) != 3 || request(USER_READ_BYTE, 0) != role ||
        request(USER_PUTCHAR, role) != 1) terminate(1);
    terminate(0);
}
