#include <yuti/log.h>
#include "arch/x86_64/io.h"

enum { COM1 = 0x3f8 };

void serial_init(void) {
    out8(COM1+1, 0);       /* polling */
    out8(COM1+3, 0x80);
    out8(COM1, 1);         /* divisor 1: 115200 baud */
    out8(COM1+1, 0);
    out8(COM1+3, 3);       /* 8N1 */
    out8(COM1+2, 0xc7);
    out8(COM1+4, 3);
}

/* Polling works both before the interrupt tables exist and after panic
 * disables interrupts. Bound each wait so an absent UART cannot stall boot. */
static void send(const char *s) {
    while (*s) {
        unsigned tries = 100000;
        while (!(in8(COM1+5) & 0x20))
            if (!--tries) return;
        out8(COM1, *s++);
    }
}

static void log_line(const char *level, const char *fmt, va_list args) {
    char buffer[512];
    vformat(buffer, sizeof buffer, fmt, args);
    send("["); send(level); send("] "); send(buffer); send("\r\n");
}

void klog(const char *level, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    log_line(level, fmt, args);
    va_end(args);
}

_Noreturn void panic(const char *fmt, ...) {
    __asm__ volatile("cli");
    va_list args;
    va_start(args, fmt);
    log_line("PANIC", fmt, args);
    va_end(args);
    for (;;) __asm__ volatile("hlt");
}
