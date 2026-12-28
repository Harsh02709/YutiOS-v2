#include <yuti/platform.h>
#include <cpuid.h>
#include "io.h"

/* Each extended CPUID query returns 16 bytes in four registers. Reserve
 * one extra byte because a full 48-byte brand may lack a terminator. */
void cpu_brand(char name[49]) {
    unsigned words[12];
    unsigned length = 48;
    if (__get_cpuid_max(0x80000000, 0) >= 0x80000004) {
        for (unsigned i = 0; i < 12; i += 4) {
            __cpuid(0x80000002 + i / 4, words[i], words[i+1], words[i+2], words[i+3]);
        }
    } else {
        unsigned max;
        __cpuid(0, max, words[0], words[2], words[1]); /* EBX EDX ECX */
        (void)max;
        length = 12;
    }
    const char *src = (const char *)words;
    unsigned used = 0;
    for (unsigned i = 0; i < length && src[i]; ++i) {
        if (used || src[i] != ' ')
            name[used++] = src[i];
    }
    while (used && name[used - 1] == ' ')
        --used;
    name[used] = 0;
}

static uint8_t cmos(uint8_t index) {
    out8(0x70, index);
    return in8(0x71);
}

/* In packed decimal mode the nibbles hold separate digits. For example,
 * a minutes register of 0x42 means 42 minutes. */
static unsigned decode(unsigned value, bool binary) {
    return binary ? value : (value >> 4) * 10 + (value & 15);
}

bool rtc_read(struct rtc_time *out) {
    /* Single reader, no CMOS access from IRQ handlers. Skip update-in-progress
     * and retry if a second boundary or format change straddles the snapshot. */
    for (unsigned attempt = 0; attempt < 10000; ++attempt) {
        if (cmos(0x0a) & 0x80)
            continue;
        uint8_t mode = cmos(0x0b);
        uint8_t second = cmos(0);
        uint8_t minute = cmos(2);
        uint8_t hour = cmos(4);
        uint8_t day = cmos(7);
        uint8_t month = cmos(8);
        uint8_t year = cmos(9);
        if ((cmos(0x0a) & 0x80) || cmos(0) != second || cmos(0x0b) != mode)
            continue;

        bool binary = mode & 4;
        struct rtc_time t = {
            .year = 2000 + decode(year, binary),
            .month = decode(month, binary),
            .day = decode(day, binary),
            .hour = decode(hour & 0x7f, binary),
            .minute = decode(minute, binary),
            .second = decode(second, binary)
        };
        if (!(mode & 2)) {
            if (!t.hour || t.hour > 12)
                return false;
            t.hour = (t.hour % 12) + ((hour & 0x80) ? 12 : 0);
        }
        if (t.year > 2099 || !t.month || t.month > 12 || !t.day || t.day > 31 ||
            t.hour >= 24 || t.minute >= 60 || t.second >= 60)
            return false;
        *out = t;
        return true;
    }
    return false;
}
