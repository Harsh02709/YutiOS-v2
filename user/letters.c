#include "runtime.h"

/* The consumer can read only its pipe. Break ties alphabetically. */
__attribute__((section(".text.start"))) _Noreturn void _start(void) {
    if (request(USER_READ_BYTE, 0) != UINT64_MAX || request(USER_SEND, 'x') != UINT64_MAX)
        terminate(1);
    unsigned counts[26] = {0}, total = 0, distinct = 0, best = 0;
    for (;;) {
        uint64_t c = request(USER_RECEIVE, 0);
        /* An empty pipe with a live writer blocks inside the kernel. This
         * sentinel ends the stream once the last buffered byte is gone. */
        if (c == UINT64_MAX) break;
        if (c < 'a' || c > 'z' || ++total > USER_INPUT_MAX) terminate(1);
        if (++counts[c-'a'] == 1) ++distinct;
    }
    for (unsigned i = 1; i < 26; ++i)
        if (counts[i] > counts[best]) best = i;
    print_number(total);
    print(total == 1 ? " letter, " : " letters, ");
    print_number(distinct);
    print(" distinct");
    if (total) {
        print(", top ");
        request(USER_PUTCHAR, 'a' + best);
        print(" (");
        print_number(counts[best]);
        print(")");
    }
    terminate(0);
}
