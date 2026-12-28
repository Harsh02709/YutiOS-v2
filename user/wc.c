#include "runtime.h"

__attribute__((section(".text.start"))) _Noreturn void _start(void) {
    /* The kernel grants just one byte string, never a pathname. */
    if (request(USER_READ_BYTE, UINT64_MAX) != UINT64_MAX) terminate(1);
    unsigned lines = 0, words = 0, bytes = 0;
    int in_word = 0;
    for (;;) {
        uint64_t c = request(USER_READ_BYTE, bytes);
        if (c == UINT64_MAX) break;
        if (bytes == USER_INPUT_MAX || c > UINT8_MAX) terminate(1);
        ++bytes;
        /* The input "one two" has two words, seven bytes and zero newlines. */
        if (c == '\n') ++lines;
        int space = c == ' ' || (c >= '\t' && c <= '\r');
        if (!space && !in_word) ++words;
        in_word = !space;
    }
    print_number(lines);
    print(lines == 1 ? " line, " : " lines, ");
    print_number(words);
    print(words == 1 ? " word, " : " words, ");
    print_number(bytes);
    print(bytes == 1 ? " byte" : " bytes");
    terminate(0);
}
