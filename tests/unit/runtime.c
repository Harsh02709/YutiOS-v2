#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <yuti/log.h>

int main(void) {
    char b[128];
    /* Like snprintf, format reports the full length even when only
     * three characters and the terminator fit. */
    assert(format(b, 4, "%s", "hello") == 5 && !strcmp(b, "hel"));
    assert(format(NULL, 0, "%c", 'A') == 1);
    format(b, sizeof b, "%ld %zu %02u %x %%", INT64_MIN, SIZE_MAX, 4u, 255u);
    assert(!strcmp(b, "-9223372036854775808 18446744073709551615 04 ff %"));
    strcpy(b, "1234");
    memmove(b+1, b, 5);
    assert(!strcmp(b, "11234"));
    memmove(b, b+1, 5);
    assert(!strcmp(b, "1234") && strstr(b, "34") == b+2);
    assert(!strstr(b, "12345") && strchr(b, 0) == b+4);
    puts("runtime: PASS");
}
