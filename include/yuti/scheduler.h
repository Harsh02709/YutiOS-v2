#ifndef YUTI_SCHEDULER_H
#define YUTI_SCHEDULER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
#define WORKER_LIMIT 8
struct worker_info {
    unsigned id;
    const char *name;
    const char *state;
    uint64_t switches;
};

/* One CPU, kernel threads only. Yield at an ordinary C call boundary with
 * interrupts enabled, never from an interrupt handler or a critical section.
 * Slot zero is the permanent desktop. Other stacks are reclaimed on return. */
void scheduler_init(void);
/* Name and argument are borrowed until the worker returns. */
unsigned worker_start(const char *name, void (*fn)(void *), void *arg);
void worker_yield(void);
void worker_sleep(uint64_t delay);
/* Cooperative thread context only. Notify a live non-desktop worker by
 * ID. Flags latch before a wait, and repeat sends of the same bit coalesce.
 * Sending makes a matching waiter ready without switching stacks. */
bool worker_notify(unsigned id, uint32_t flags);
/* Non-desktop workers wait for any masked bit or an absolute PIT deadline
 * within INT64_MAX ticks of now. Use ticks() to poll. Return and consume
 * matching bits only. A pending signal wins over timeout (zero return). */
uint32_t worker_wait_until(uint32_t mask, uint64_t deadline);
size_t worker_list(struct worker_info out[WORKER_LIMIT]);
YUTI_END_DECLS

#endif
