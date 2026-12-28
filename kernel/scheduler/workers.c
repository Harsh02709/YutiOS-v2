#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>
#include <yuti/platform.h>
#include <yuti/scheduler.h>

/* Slot zero is the desktop. It stays runnable so other workers can sleep
 * or finish. Kernel workers give up the CPU explicitly, independently
 * of the timer-driven user tasks in arch/x86_64/program.c. */
enum state { EMPTY, READY, RUNNING, SLEEPING, WAITING, FINISHED };
enum { STACK_PAGES = 8 };
struct worker {
    enum state state;
    unsigned id;
    const char *name;
    void *stack;
    uintptr_t *sp;
    void (*fn)(void *);
    void *arg;
    uint64_t since, delay, switches;
    uint32_t pending, mask;
};

static struct worker workers[WORKER_LIMIT];
static unsigned current, next_id = 1;
extern void context_switch(uintptr_t **old_sp, uintptr_t *new_sp);
extern void worker_entry(void);
extern bool check_context(void);

size_t worker_list(struct worker_info out[WORKER_LIMIT]) {
    static const char *const names[] = {"empty", "ready", "running", "sleeping", "waiting", "finished"};
    size_t n = 0;
    for (unsigned i = 0; i < WORKER_LIMIT; i++) {
        struct worker *w = &workers[i];
        if (w->state != EMPTY && w->state != FINISHED)
            out[n++] = (struct worker_info){w->id,w->name,names[w->state],w->switches};
    }
    return n;
}

unsigned worker_start(const char *name, void (*fn)(void *), void *arg) {
    if (!name || !*name || !fn || !next_id || !workers[0].id) return 0;
    unsigned i = 1;
    while (i < WORKER_LIMIT && workers[i].state != EMPTY) ++i;
    if (i == WORKER_LIMIT) return 0;
    void *base = vm_alloc(STACK_PAGES);
    if (!base) return 0;
    /* Zeroed slots for r15..rbp followed by a synthetic return address. */
    uintptr_t *sp = (uintptr_t *)((uintptr_t)base + STACK_PAGES * PAGE_SIZE) - 7;
    sp[6] = (uintptr_t)worker_entry;
    workers[i] = (struct worker){
        .state=READY, .id=next_id++, .name=name, .stack=base, .sp=sp, .fn=fn, .arg=arg
    };
    return workers[i].id;
}

/* A worker cannot free the stack it is running on. A previously suspended
 * worker reclaims finished stacks when it returns from context_switch. */
static void reap(void) {
    for (unsigned i = 1; i < WORKER_LIMIT; ++i) {
        if (workers[i].state != FINISHED) continue;
        if (i == current || !vm_free(workers[i].stack)) panic("invalid worker stack");
        workers[i] = (struct worker){0};
    }
}

void worker_yield(void) {
    struct worker *prev = &workers[current];
    if (prev->state == RUNNING) prev->state = READY;
    uint64_t now = ticks();
    /* Visit the current slot last. If nobody else can run, the desktop
     * can resume immediately without changing stacks. */
    for (unsigned offset = 1; offset <= WORKER_LIMIT; ++offset) {
        unsigned i = (current + offset) % WORKER_LIMIT;
        struct worker *w = &workers[i];
        if ((w->state == SLEEPING || w->state == WAITING) && now - w->since >= w->delay)
            w->state = READY;
        if (w->state != READY) continue;
        w->state = RUNNING;
        if (i == current) return;
        current = i;
        w->switches++;
        context_switch(&prev->sp, w->sp);
        reap();
        return;
    }
    panic("desktop absent from run queue");
}

void worker_sleep(uint64_t delay) {
    if (!current) panic("desktop cannot sleep");
    if (delay) {
        struct worker *w = &workers[current];
        w->since = ticks();
        w->delay = delay;
        w->state = SLEEPING;
    }
    worker_yield();
}

bool worker_notify(unsigned id, uint32_t flags) {
    if (!id || !flags) return false;
    for (unsigned i = 1; i < WORKER_LIMIT; ++i) {
        struct worker *w = &workers[i];
        if (w->id != id || w->state == FINISHED) continue;
        w->pending |= flags;
        if (w->state == WAITING && (flags & w->mask)) w->state = READY;
        return true;
    }
    return false;
}

uint32_t worker_wait_until(uint32_t mask, uint64_t deadline) {
    if (!current) panic("desktop cannot wait");
    struct worker *w = &workers[current];
    uint64_t now = ticks(), delay = deadline - now;
    /* Only a cooperative peer can send. No producer can run between
     * checking pending bits and publishing the wait at the switch. */
    if (!(w->pending & mask) && delay && delay <= INT64_MAX) {
        w->mask = mask;
        w->since = now;
        w->delay = delay;
        w->state = WAITING;
        worker_yield();
        w->mask = 0;
    }
    uint32_t received = w->pending & mask;
    w->pending &= ~mask;
    return received;
}

_Noreturn void worker_run(unsigned misalignment) {
    if (misalignment) panic("worker ABI stack misalignment");
    struct worker *w = &workers[current];
    w->fn(w->arg);
    w->state = FINISHED;
    worker_yield();
    panic("resumed a finished worker");
}

static void probe(void *arg) {
    /* Each probe appends its slot digit on both sides of a yield. Two
     * complete rounds through slots 1 and 2 leave the sequence 1212. */
    unsigned *sequence = arg;
    *sequence = *sequence * 10 + current;
    if (!check_context()) panic("worker register loss");
    *sequence = *sequence * 10 + current;
}

void scheduler_init(void) {
    if (workers[0].id) panic("scheduler initialized twice");
    workers[0] = (struct worker){.id=next_id++, .name="Desktop", .state=RUNNING};
    size_t free = memory_stats().free_pages;
    unsigned sequence = 0;
    if (!worker_start("Probe A",probe,&sequence) || !worker_start("Probe B",probe,&sequence))
        panic("worker stack allocation failed");
    if (!check_context() || sequence != 12) panic("scheduler first round failed");
    worker_yield();
    if (sequence != 1212 || memory_stats().free_pages != free || !memory_check())
        panic("scheduler stack recovery failed");
    klog("INFO","scheduler ready: cooperative, ABI, registers, round robin and stack reuse checked");
}
