#include "runtime.h"

/* Send only folded ASCII letters. No filenames or user pointers cross. */
__attribute__((section(".text.start"))) _Noreturn void _start(void) {
    /* A sender can neither read back its output nor send a ninth bit. */
    if (request(USER_RECEIVE, 0) != UINT64_MAX || request(USER_SEND, 256) != UINT64_MAX)
        terminate(1);
    for (unsigned i = 0; i <= USER_INPUT_MAX; ++i) {
        uint64_t c = request(USER_READ_BYTE, i);
        if (c == UINT64_MAX) terminate(0);
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c >= 'a' && c <= 'z' && request(USER_SEND, c) != 1) terminate(1);
    }
    terminate(1);
}
