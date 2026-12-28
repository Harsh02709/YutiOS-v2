#include <string.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>

/* One private subtree of Limine's four-level address space. Use only its
 * first 128 MiB. A single run of permanent tables keeps the leaf entries
 * contiguous in the HHDM. Data frames need not be contiguous. */
#define BASE UINT64_C(0xffffc00000000000)
#define FRAME UINT64_C(0x000ffffffffff000)
#define NX (UINT64_C(1) << 63)
enum {
    ENTRIES = PAGE_SIZE / sizeof(uint64_t),
    TABLES = 64, PAGES = TABLES * ENTRIES,
    PRESENT = 1, WRITE = 2, USER = 4, FIRST = 1 << 9  /* software bit in leaf entries */
};

static volatile uint64_t *leaf;
static uintptr_t direct;
static uint64_t kernel_root;

static uint64_t active_root(void) {
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3) :: "memory");
    return cr3 & FRAME;
}

static void invalidate(uintptr_t address) {
    __asm__ volatile("invlpg (%0)" :: "r"(address) : "memory");
}

/* This helper covers only the kernel arena at BASE. The page table
 * supplies the physical frame and the byte offset stays unchanged. */
uint64_t vm_translate(const void *address) {
    uintptr_t offset = (uintptr_t)address - BASE;
    if (!leaf || offset >= PAGES * PAGE_SIZE)
        return 0;
    uint64_t entry = leaf[offset / PAGE_SIZE];
    return entry & PRESENT ? (entry & FRAME) + offset % PAGE_SIZE : 0;
}

/* Every run ends at a non-present guard. Invalidate before recycling each
 * physical frame. Only one CPU uses this address space. */
static void unmap(size_t i) {
    while (i < PAGES && (leaf[i] & PRESENT)) {
        uint64_t frame = leaf[i] & FRAME;
        leaf[i] = 0;
        invalidate(BASE + i * PAGE_SIZE);
        if (!page_free(frame, 1))
            panic("paging frame ownership lost");
        ++i;
    }
}

bool vm_free(void *base) {
    uintptr_t offset = (uintptr_t)base - BASE;
    if (!leaf || offset >= PAGES * PAGE_SIZE || offset % PAGE_SIZE)
        return false;
    size_t first = offset / PAGE_SIZE;
    if ((leaf[first] & (PRESENT | FIRST)) != (PRESENT | FIRST))
        return false;
    unmap(first);
    return true;
}

void *vm_alloc(size_t pages) {
    if (!leaf || !pages || pages > PAGES - 2 || pages > memory_stats().free_pages)
        return NULL;

    /* Look for [guard][requested pages][guard]. Only the middle gets
     * mappings, so touching a guard faults. Adjacent runs can share one
     * guard. FIRST lets vm_free reject a pointer into the middle. */
    size_t gap = 0;
    for (size_t end = 0; end < PAGES; ++end) {
        gap = leaf[end] & PRESENT ? 0 : gap + 1;
        if (gap < pages + 2)
            continue;
        size_t first = end - pages;
        for (size_t i = first; i < end; ++i) {
            uint64_t frame = page_alloc(1);
            if (!frame) {
                unmap(first);
                return NULL;
            }
            memset((void *)(direct + frame), 0, PAGE_SIZE);
            leaf[i] = frame | NX | WRITE | PRESENT | (i == first ? FIRST : 0);
            invalidate(BASE + i * PAGE_SIZE);
        }
        return (void *)(BASE + first * PAGE_SIZE);
    }
    return NULL;
}

/* Disposable lower half for a one-page program and a single stack page.
 * Track ownership separately from the tables so we never free shared
 * upper directories or follow mutable page entries during teardown. */
enum { ROOT, PDPT, PD, PT, CODE, STACK, PROBE_FRAMES };
static uint64_t probes[VM_PROBE_LIMIT][PROBE_FRAMES];
#define STACK_BASE (VM_PROBE_STACK_TOP - PAGE_SIZE)
_Static_assert(VM_PROBE_CODE % PAGE_SIZE == 0 && STACK_BASE % PAGE_SIZE == 0 &&
               VM_PROBE_CODE + 2*PAGE_SIZE <= STACK_BASE &&
               VM_PROBE_CODE >> 21 == STACK_BASE >> 21 && STACK_BASE < (UINT64_C(1) << 47),
               "probe needs aligned, guarded pages within one low-half PT");

/* Root zero identifies a free slot. The root is allocated first and
 * released last, even during rollback of a partial allocation. */
static uint64_t *find_probe(uint64_t root) {
    for (unsigned i = 0; i < VM_PROBE_LIMIT; ++i)
        if (probes[i][ROOT] == root)
            return probes[i];
    return NULL;
}

static void release_probe(uint64_t *probe) {
    for (unsigned i = PROBE_FRAMES; i-- > 0;) {
        if (!probe[i]) continue;
        memset((void *)(direct + probe[i]), 0, PAGE_SIZE);
        if (!page_free(probe[i], 1))
            panic("probe frame ownership lost");
        probe[i] = 0;
    }
}

static uint64_t build_probe(uint64_t active, const void *text, size_t length) {
    if (!kernel_root || active != kernel_root ||
        !text || !length || length > PAGE_SIZE)
        return 0;

    uint64_t *probe = find_probe(0);
    if (!probe) return 0;
    uint64_t *page[PROBE_FRAMES];
    for (unsigned i = 0; i < PROBE_FRAMES; ++i) {
        uint64_t frame = page_alloc(1);
        if (!frame || (frame & ~FRAME)) {
            if (frame && !page_free(frame, 1)) panic("invalid probe frame");
            release_probe(probe);
            return 0;
        }
        probe[i] = frame;
        page[i] = (uint64_t *)(direct + frame);
        memset(page[i], 0, PAGE_SIZE);
    }
    memcpy(page[CODE], text, length);

    /* A cleared U/S bit at level four restricts the entire shared half to
     * supervisors. Never alter Limine's entries or any shared lower table. */
    const volatile uint64_t *kernel = (const volatile uint64_t *)(direct + kernel_root);
    for (unsigned i = ENTRIES/2; i < ENTRIES; ++i)
        page[ROOT][i] = kernel[i] & ~(uint64_t)USER;

    /* Four levels each consume 9 address bits above the 12-bit offset.
     * The parent entries allow writes. At the leaves, code is read-only
     * and executable, while the writable stack has NX set. */
    const uint64_t link = PRESENT | USER | WRITE;
    page[ROOT][VM_PROBE_CODE >> 39]            = probe[PDPT] | link;
    page[PDPT][(VM_PROBE_CODE >> 30) & 511]   = probe[PD] | link;
    page[PD][(VM_PROBE_CODE >> 21) & 511]     = probe[PT] | link;
    page[PT][(VM_PROBE_CODE >> 12) & 511]     = probe[CODE] | PRESENT | USER;
    page[PT][(STACK_BASE >> 12) & 511]        = probe[STACK] | link | NX;
    return probe[ROOT];
}

static bool destroy_probe(uint64_t active, uint64_t root) {
    if (!root || !kernel_root || active != kernel_root) return false;
    uint64_t *probe = find_probe(root);
    if (!probe) return false;
    release_probe(probe);
    return true;
}

uint64_t vm_probe_create(const void *text, size_t length) {
    return build_probe(active_root(), text, length);
}

bool vm_probe_destroy(uint64_t root) {
    return destroy_probe(active_root(), root);
}

static void self_test(void) {
    size_t free = memory_stats().free_pages;
    uint8_t *a = vm_alloc(2), *b = vm_alloc(1);
    if (!a || !b || vm_alloc(0) || vm_alloc(SIZE_MAX) || vm_alloc(PAGES - 1) ||
        vm_translate((void *)((uintptr_t)a - 1)) || vm_translate(a + 2 * PAGE_SIZE) ||
        vm_free(NULL) || vm_free(a + 1) || vm_free(a + PAGE_SIZE) ||
        vm_free(a + 2 * PAGE_SIZE) || vm_free((void *)direct))
        panic("paging bounds test failed");

    /* Check both directions through distinct CPU mappings, including the
     * last byte of a page. Volatile accesses make aliasing explicit. */
    uint64_t pa = vm_translate(a + 2 * PAGE_SIZE - 1);
    if (!pa || pa % PAGE_SIZE != PAGE_SIZE - 1)
        panic("paging translation failed");
    volatile uint8_t *alias = (volatile uint8_t *)(direct + pa);
    volatile uint8_t *last = a + 2 * PAGE_SIZE - 1;
    *last = 0x42;
    if (*alias != 0x42)
        panic("paging alias write failed");
    *alias = 0x24;
    *(volatile uint8_t *)a = 0x37;
    *b = 0x81;
    if (*last != 0x24 || !vm_free(a) || vm_free(a) || vm_translate(a))
        panic("paging release failed");

    /* Hold the first returned frame to force a different physical backing
     * for the same virtual range and exercise TLB invalidation. */
    uint64_t held = page_alloc(1);
    uint8_t *again = vm_alloc(2);
    if (!held || again != a || *(volatile uint8_t *)again || again[2 * PAGE_SIZE - 1] ||
        *b != 0x81 ||
        !vm_free(again) || !page_free(held, 1) || !vm_free(b) ||
        memory_stats().free_pages != free || !memory_check())
        panic("paging reuse failed");
}

void paging_init(uintptr_t hhdm) {
    uint64_t cr4;
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    if (cr4 & (1u << 12))  /* LA57 */
        panic("paging requires four levels");
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xc0000080u));  /* EFER */
    if (!(lo & (1u << 11)))
        panic("paging requires NX enabled");

    direct = hhdm;
    kernel_root = active_root();
    /* CR3 identifies a physical frame. Add Limine's direct-map offset to
     * access the same page as a C array while installing our subtree. */
    volatile uint64_t *root = (volatile uint64_t *)(direct + kernel_root);
    size_t slot = (BASE >> 39) & (ENTRIES - 1);
    if (root[slot])
        panic("paging arena conflicts with boot mappings");

    uint64_t run = page_alloc(2 + TABLES);
    if (!run)
        panic("no memory for paging tables");
    uint64_t *pdpt = (uint64_t *)(direct + run);
    uint64_t *pd = pdpt + ENTRIES;
    memset(pdpt, 0, (2 + TABLES) * PAGE_SIZE);
    leaf = pd + ENTRIES;
    for (size_t i = 0; i < TABLES; ++i)
        pd[i] = (run + (2 + i) * PAGE_SIZE) | WRITE | PRESENT;
    pdpt[0] = (run + PAGE_SIZE) | WRITE | PRESENT;
    /* Publish the complete, supervisor-only subtree in one aligned store. */
    __asm__ volatile("" ::: "memory");
    root[slot] = run | WRITE | PRESENT;
    self_test();
    klog("INFO", "paging ready: 4 levels, 128 MiB, NX, guards and frame reuse checked");
}
