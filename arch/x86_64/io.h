#ifndef YUTI_X86_IO_H
#define YUTI_X86_IO_H

#include <stdint.h>

static inline void out8(uint16_t port, uint8_t data) {
    __asm__ volatile("outb %0, %1" :: "a"(data), "Nd"(port) : "memory");
}

static inline uint8_t in8(uint16_t port) {
    uint8_t data;
    __asm__ volatile("inb %1, %0" : "=a"(data) : "Nd"(port) : "memory");
    return data;
}

/* Pair these around short accesses to state shared with an IRQ handler.
 * Saving IF allows nesting. An inner restore must leave interrupts off
 * if the outer caller already masked them. */
static inline uint64_t irq_save(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return flags;
}

static inline void irq_restore(uint64_t flags) {
    if (flags & (1u << 9))
        __asm__ volatile("sti" ::: "memory");
}

#endif
