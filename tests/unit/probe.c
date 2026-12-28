/* Supply simulated CR3 values to the internal helpers. No privileged
 * instructions execute here. QEMU checks the real root switches. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../memory/paging.c"

enum { RAM_PAGES = 64 };
static _Alignas(PAGE_SIZE) uint64_t ram[RAM_PAGES][ENTRIES];
static const uint8_t sample[] = {0x31, 0xc0, 0xcd, 0x80};
static const uint8_t other[PAGE_SIZE] = {0x90, [PAGE_SIZE-1] = 0xcc};
static const uint64_t zero[ENTRIES];
static uint64_t original[ENTRIES];

_Noreturn void panic(const char *fmt, ...) { (void)fmt; abort(); }
void klog(const char *level, const char *fmt, ...) { (void)level; (void)fmt; }

static uint64_t *table(uint64_t entry) {
    size_t page = (entry & FRAME) / PAGE_SIZE;
    assert(page > 1 && page < RAM_PAGES);
    return ram[page];
}

static uint64_t *child(uint64_t *parent, unsigned index) {
    assert((parent[index] & ~FRAME) == (PRESENT | USER | WRITE));
    return table(parent[index]);
}

/* Collect actual mapped frames independently of the ownership records. */
struct mapping {
    uint64_t root, *page[PROBE_FRAMES];
};

static struct mapping create(const uint8_t *text, size_t length) {
    size_t free = memory_stats().free_pages;
    uint64_t root = build_probe(kernel_root,text,length);
    assert(root && memory_stats().free_pages == free - PROBE_FRAMES);
    uint64_t *top = table(root), *a = child(top,0), *b = child(a,0), *c = child(b,2);
    for (unsigned i = 0; i < ENTRIES; ++i) {
        if (i && i < 256) assert(!top[i]);
        if (i >= 256) assert(top[i] == (original[i] & ~(uint64_t)USER));
        if (i) assert(!a[i]);
        if (i != 2) assert(!b[i]);
        if (i != 0 && i != 3) assert(!c[i]);
    }
    assert((c[0] & ~FRAME) == (PRESENT | USER));
    assert((c[3] & ~FRAME) == (PRESENT | USER | WRITE | NX));
    assert(!memcmp(table(c[0]),text,length));
    assert(!memcmp((uint8_t *)table(c[0])+length,zero,PAGE_SIZE-length));
    assert(!memcmp(table(c[3]),zero,PAGE_SIZE));
    struct mapping m = {root, {top, a, b, c, table(c[0]), table(c[3])}};
    for (unsigned i=0; i<PROBE_FRAMES; ++i)
        for (unsigned j=0; j<i; ++j)
            assert(m.page[i] != m.page[j]);
    m.page[STACK][ENTRIES-1] = root;
    return m;
}

static void destroy(struct mapping m) {
    size_t free = memory_stats().free_pages;
    assert(destroy_probe(kernel_root,m.root));
    assert(!destroy_probe(kernel_root,m.root));
    assert(memory_stats().free_pages == free + PROBE_FRAMES && memory_check());
    for (unsigned i=0; i<PROBE_FRAMES; ++i)
        assert(!memcmp(m.page[i],zero,PAGE_SIZE));
    assert(!memcmp(original,ram[1],PAGE_SIZE));
}

/* Leave an isolated free page after each failure. Check rollback at
 * each allocation boundary, including while a sibling root is live. */
static void exhaust(const uint64_t *held) {
    for (unsigned i=0; i<PROBE_FRAMES; ++i) {
        assert(!build_probe(kernel_root,sample,sizeof sample));
        assert(memory_stats().free_pages == i && memory_check());
        for (unsigned j=0; j<i; ++j)
            assert(!memcmp(table(held[2*j]),zero,PAGE_SIZE));
        memset(table(held[2*i]),0xa5,PAGE_SIZE);
        assert(page_free(held[2*i],1));
    }
}

static void pair(struct mapping first, bool reverse, bool spare) {
    uint64_t before[PROBE_FRAMES][ENTRIES];
    for (unsigned i=0; i<PROBE_FRAMES; ++i)
        memcpy(before[i],first.page[i],PAGE_SIZE);
    assert(!build_probe(first.root,other,sizeof other));
    struct mapping second = create(other,sizeof other);
    for (unsigned i=0; i<PROBE_FRAMES; ++i) {
        assert(!memcmp(before[i],first.page[i],PAGE_SIZE));
        for (unsigned j=0; j<PROBE_FRAMES; ++j)
            assert(first.page[i] != second.page[j]);
    }
    size_t free = memory_stats().free_pages;
    if (spare) assert(free >= PROBE_FRAMES);
    assert(!build_probe(kernel_root,sample,sizeof sample));
    assert(!destroy_probe(first.root,first.root));
    assert(!destroy_probe(first.root,second.root));
    assert(!destroy_probe(second.root,first.root));
    assert(!destroy_probe(kernel_root,kernel_root));
    assert(!destroy_probe(kernel_root,second.root|1));
    assert(!destroy_probe(kernel_root,first.page[ROOT][0] & FRAME));
    assert(memory_stats().free_pages == free && memory_check());

    struct mapping drop = reverse ? second : first;
    struct mapping keep = reverse ? first : second;
    for (unsigned i=0; i<PROBE_FRAMES; ++i)
        memcpy(before[i],keep.page[i],PAGE_SIZE);
    /* Ownership must not be inferred from a modified page table. */
    drop.page[PT][3] = keep.page[PT][3];
    destroy(drop);
    struct mapping replacement = create(sample,sizeof sample);
    destroy(replacement);
    for (unsigned i=0; i<PROBE_FRAMES; ++i)
        assert(!memcmp(before[i],keep.page[i],PAGE_SIZE));
    destroy(keep);
}

int main(void) {
    memset(ram,0xa5,sizeof ram);
    direct = (uintptr_t)ram;
    struct memory_region region = {2*PAGE_SIZE,sizeof ram - 2*PAGE_SIZE};
    assert(memory_init(&region,1,direct));
    kernel_root = PAGE_SIZE;
    for (unsigned i=0; i<ENTRIES; ++i)
        original[i] = ram[1][i] = (uint64_t)i*PAGE_SIZE | PRESENT | USER | WRITE | NX;
    size_t total = memory_stats().free_pages;
    assert(!build_probe(kernel_root,NULL,1));
    assert(!build_probe(kernel_root,sample,0));
    assert(!build_probe(kernel_root,sample,PAGE_SIZE+1));
    assert(!build_probe(0,sample,sizeof sample));
    assert(!destroy_probe(kernel_root,0));
    assert(memory_stats().free_pages == total);

    /* Check the live-root limit independently of memory exhaustion. */
    for (unsigned i=0; i<16; ++i) {
        pair(create(sample,sizeof sample),i % 2,true);
        assert(memory_stats().free_pages == total && memory_check());
    }

    uint64_t held[RAM_PAGES];
    for (size_t i=0; i<total; ++i)
        assert((held[i] = page_alloc(1)));
    exhaust(held);
    struct mapping first = create(sample,sizeof sample);
    exhaust(held + 2*PROBE_FRAMES);
    assert(!memcmp(first.page[CODE],sample,sizeof sample));
    assert(first.page[STACK][ENTRIES-1] == first.root);
    pair(first,false,false);
    for (size_t i=0; i<total; ++i)
        if (i >= 4*PROBE_FRAMES || i % 2) assert(page_free(held[i],1));
    assert(memory_stats().free_pages == total && memory_check());
    puts("PASS two private probe roots, privilege bits, guards, rollback, scrubbing and reuse");
    return 0;
}
