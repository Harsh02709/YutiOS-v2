#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/memory.h>

/* A synthetic higher-half direct map. Include a hole, partial pages, a region
 * too small to manage and enough RAM to require multiple descriptor pages. */
enum { FRAMES = 4221, AVAILABLE = 4204 };
static _Alignas(PAGE_SIZE) unsigned char ram[FRAMES * PAGE_SIZE];
static uint64_t held[AVAILABLE];

static void init_test(void) {
    uintptr_t offset = (uintptr_t)ram;
    struct memory_region map[] = {
        { 0, 10 * PAGE_SIZE },
        { 15 * PAGE_SIZE + 1, 4200 * PAGE_SIZE - 2 },
        { 4220 * PAGE_SIZE, PAGE_SIZE },
    };
    struct memory_region bad[] = {
        { PAGE_SIZE, PAGE_SIZE * 3 },
        { PAGE_SIZE * 3, PAGE_SIZE * 4 },
        { UINT64_MAX - 2, 8 },
    };

    memset(ram, 0xa5, sizeof ram);
    assert(!memory_check());
    assert(!memory_init(NULL, 1, offset));
    assert(!memory_init(map, 3, offset + 1));
    assert(!memory_init(bad, 2, offset));
    assert(!memory_init(&bad[2], 1, offset));
    assert(!memory_init(&map[2], 1, offset));
    assert(memory_init(map, 3, offset));
    assert(!memory_init(map, 3, offset));
    assert(memory_stats().total_pages == AVAILABLE);
    assert(memory_stats().free_pages == AVAILABLE);
    assert(memory_check());
}

static void page_test(void) {
    bool seen[FRAMES] = {0};
    assert(!page_alloc(0) && !page_alloc(SIZE_MAX));
    assert(!page_alloc(AVAILABLE));  /* no run can span a hole */
    assert(!page_free(PAGE_SIZE, 1));  /* metadata */
    for (size_t i = 0; i < AVAILABLE; ++i) {
        held[i] = page_alloc(1);
        size_t f = held[i] / PAGE_SIZE;
        assert(held[i] % PAGE_SIZE == 0);
        assert((f >= 2 && f < 10) || (f >= 18 && f < 4214));
        assert(!seen[f]);
        seen[f] = true;
        memset(&ram[held[i]], 0x5a, PAGE_SIZE);
    }
    assert(!page_alloc(1) && !kmalloc(1));
    assert(memory_check() && !memory_stats().free_pages);
    assert(!page_free(held[0], 2));  /* two separate runs */
    for (size_t i = 0; i < AVAILABLE; i += 2)
        assert(page_free(held[i], 1));
    assert(!page_alloc(2));  /* fragmented */
    for (size_t i = 1; i < AVAILABLE; i += 2)
        assert(page_free(held[i], 1));

    uint64_t run = page_alloc(3);
    assert(run && !page_free(run, 0) && !page_free(run, SIZE_MAX));
    assert(!page_free(run + 1, 3) && !page_free(run, 2));
    assert(!page_free(run + PAGE_SIZE, 2) && !page_free(run, 4));
    assert(page_free(run, 3) && !page_free(run, 3));
    assert(memory_check());
}

static void heap_test(void) {
    assert(!kmalloc(0) && !kmalloc(SIZE_MAX) && !kmalloc(SIZE_MAX - PAGE_SIZE));
    assert(kfree(NULL) && !kfree(ram));
    unsigned char *left = kmalloc(501);
    void *middle = kmalloc(667), *right = kmalloc(331);
    void *guard = kmalloc(2400);
    assert(left && middle && right && guard);
    assert(!kfree(left + 16));
    assert(!page_free((uintptr_t)left - (uintptr_t)ram - 32, 1));
    struct memory_stats s = memory_stats();
    assert(s.heap_bytes == 3899 && s.heap_peak == s.heap_bytes && s.heap_reserved == PAGE_SIZE);

    /* Reuse requires coalescing both sides because no new pages remain. */
    for (size_t i = 0; i < AVAILABLE - 1; ++i)
        assert((held[i] = page_alloc(1)) != 0);
    assert(kfree(left) && !kfree(left) && kfree(right));
    assert(!kmalloc(1500));
    assert(kfree(middle) && memory_check());
    void *merged = kmalloc(1500);
    assert(merged == left);
    assert(kfree(guard) && kfree(merged) && !kfree(merged));
    assert(memory_stats().heap_reserved == 0 && memory_stats().free_pages == 1);
    for (size_t i = 0; i < AVAILABLE - 1; ++i)
        assert(page_free(held[i], 1));
    assert(memory_check());
}

static unsigned random_word(void) {
    static unsigned state = 42;
    state = state * 1664525u + 1013904223u;
    return state;
}

static void stress_test(void) {
    enum { SLOTS = 80, STEPS = 20000 };
    unsigned char *live[SLOTS] = {0};
    size_t sizes[SLOTS] = {0};
    size_t bytes = 0;
    for (size_t i = 0; i < STEPS + SLOTS; ++i) {
        size_t j = i < STEPS ? (random_word() >> 8) % SLOTS : i - STEPS;
        if (live[j]) {
            for (size_t k = 0; k < sizes[j]; ++k)
                assert(live[j][k] == j + 1);
            bytes -= sizes[j];
            assert(kfree(live[j]));
            live[j] = NULL;
        } else if (i < STEPS) {
            sizes[j] = random_word() % (3 * PAGE_SIZE) + 1;
            live[j] = kmalloc(sizes[j]);
            assert(live[j] && (uintptr_t)live[j] % 16 == 0);
            /* A different byte per slot makes overlapping allocations
             * visible when the older block is checked before free. */
            memset(live[j], (int)j + 1, sizes[j]);
            bytes += sizes[j];
        }
        assert(memory_stats().heap_bytes == bytes);
        if (i % 50 == 0)
            assert(memory_check());
    }
    assert(memory_stats().free_pages == AVAILABLE && !bytes && memory_check());
    for (size_t i = 0; i < sizeof ram; ++i) {
        size_t frame = i / PAGE_SIZE;
        if (!frame || (frame >= 10 && frame < 16) || frame >= 4214)
            assert(ram[i] == 0xa5);
    }
}

int main(void) {
    init_test();
    page_test();
    heap_test();
    stress_test();
    puts("memory: map, frames, heap and 20000 randomized operations passed");
    return 0;
}
