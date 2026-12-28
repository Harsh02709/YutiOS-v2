/* Run the production context switch on real x86-64 stacks with a fake PIT. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>
#include <yuti/scheduler.h>

static uint64_t now;
static size_t allocated;
static bool fail;
uint64_t ticks(void) { return now; }

void *vm_alloc(size_t pages) {
    if (fail) return NULL;
    void *base = aligned_alloc(PAGE_SIZE,pages*PAGE_SIZE);
    assert(base);
    allocated += pages;
    return memset(base,0,pages*PAGE_SIZE);
}

bool vm_free(void *base) {
    assert(allocated >= 8);
    allocated -= 8;
    free(base);
    return true;
}

bool memory_check(void) { return allocated == 0; }
struct memory_stats memory_stats(void) {
    return (struct memory_stats){.free_pages = 256-allocated};
}

void klog(const char *level, const char *fmt, ...) { (void)level; (void)fmt; }
_Noreturn void panic(const char *fmt, ...) {
    fprintf(stderr,"scheduler panic: %s\n",fmt);
    abort();
}

static int trace[4*WORKER_LIMIT], used;

static void run(void *arg) {
    int tag = *(int *)arg;
    trace[used++] = tag;
    worker_sleep(0);
    trace[used++] = tag;
    worker_sleep(tag);
    trace[used++] = tag;
}

enum { START = 1, STOP = 2, OTHER = 4 };
static int stage;

static void receive(void *arg) {
    (void)arg;
    /* Duplicate sends latch one bit, including sends before the first wait. */
    assert(worker_wait_until(START, now+10) == START);
    assert(!worker_wait_until(START, now));
    assert(!worker_wait_until(START, now-1));
    ++stage;
    assert(worker_wait_until(START | STOP, now+10) == (START | STOP));
    assert(worker_wait_until(UINT32_MAX, now) == OTHER);
    ++stage;
    uint64_t deadline = now + 5;
    assert(!worker_wait_until(STOP, deadline) && now == deadline);
    ++stage;
    worker_sleep(2);
    assert(worker_wait_until(START, now) == START);
    ++stage;
    assert(worker_wait_until(STOP, now+1) == STOP);
    /* Leave OTHER pending to exercise cleanup when the slot is reused. */
    ++stage;
}

static void empty_inbox(void *arg) {
    (void)arg;
    assert(!worker_wait_until(UINT32_MAX, now));
    ++stage;
}

static void notifications(void) {
    struct worker_info list[WORKER_LIMIT];
    now = UINT64_MAX-2;
    unsigned id = worker_start("receiver",receive,NULL);
    assert(id && !worker_notify(0,START) && !worker_notify(id,0));
    assert(!worker_notify(1,START)); /* permanent desktop */
    assert(worker_notify(id,START) && worker_notify(id,START));
    worker_yield();
    assert(stage == 1 && worker_list(list) == 2);
    assert(list[1].switches == 1 && !strcmp(list[1].state,"waiting"));
    ++now;
    assert(worker_notify(id,OTHER));
    worker_yield();
    assert(stage == 1 && worker_list(list) == 2 && list[1].switches == 1);
    assert(worker_notify(id,START) && worker_notify(id,STOP));
    assert(stage == 1 && worker_list(list) == 2 && !strcmp(list[1].state,"ready"));
    worker_yield();
    assert(stage == 2);
    now += 4; /* wrap, one tick before expiry */
    worker_yield();
    assert(stage == 2);
    ++now;
    worker_yield();
    assert(stage == 3 && worker_notify(id,START));
    worker_yield();
    assert(stage == 3); /* normal sleeps cannot be cut short */
    now += 2;
    worker_yield();
    assert(stage == 4);
    ++now;
    assert(worker_notify(id,STOP | OTHER)); /* signal exactly at deadline */
    worker_yield();
    assert(stage == 5 && !allocated && !worker_notify(id,OTHER));
    unsigned replacement = worker_start("new",empty_inbox,NULL);
    assert(replacement > id && !worker_notify(id,OTHER));
    worker_yield();
    assert(stage == 6 && !allocated && worker_list(list) == 1);
}

int main(void) {
    struct worker_info list[WORKER_LIMIT];
    scheduler_init();
    assert(!allocated && worker_list(list) == 1 && list[0].id == 1);
    assert(!worker_start(NULL,run,NULL) && !worker_start("bad",NULL,NULL));
    fail = true;
    assert(!worker_start("oom",run,NULL) && !allocated);
    fail = false;
    now = UINT64_MAX-2;
    int tags[WORKER_LIMIT];
    for (int i=1; i<WORKER_LIMIT; ++i) {
        tags[i] = i;
        assert(worker_start("sample",run,&tags[i]));
    }
    assert(!worker_start("overflow",run,NULL));
    assert(worker_list(list) == WORKER_LIMIT);
    for (int round=0; round<2; ++round) {
        worker_yield();
        assert(used == (round+1)*(WORKER_LIMIT-1));
        for (int i=1; i<WORKER_LIMIT; ++i)
            assert(trace[round*(WORKER_LIMIT-1)+i-1] == i);
    }
    assert(worker_list(list) == WORKER_LIMIT);
    for (int i=1; i<WORKER_LIMIT; ++i) {
        assert(list[i].switches == 2 && !strcmp(list[i].state,"sleeping"));
        assert(list[i].id > list[i-1].id);
    }
    for (int i=1; i<WORKER_LIMIT; ++i) {
        ++now;
        worker_yield();
        assert(used == 2*(WORKER_LIMIT-1)+i && trace[used-1] == i);
        assert(worker_list(list) == (size_t)(WORKER_LIMIT-i));
    }
    assert(!allocated && !strcmp(list[0].state,"running"));
    for (int i=0; i<128; ++i) {
        used = 0;
        assert(worker_start("reuse",run,&tags[1]));
        worker_yield();
        worker_yield();
        ++now;
        worker_yield();
        assert(!allocated && used == 3);
    }
    notifications();
    puts("PASS scheduler: context, ordering, tick wrap, capacity, notifications, deadlines and stack reuse");
}
