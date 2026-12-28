#include <yuti/memory.h>
#include <string.h>

/* Each usable interval stores its own descriptors at the beginning of
 * the region. One byte per frame tracks ownership. Gaps between RAM
 * regions therefore cost no metadata. */
enum frame { FREE, PAGES, HEAP, TAIL };

struct region {
    struct region *next;
    uint64_t base;
    size_t count, hint;
    uint8_t state[];
};

static struct region *regions;
static uintptr_t direct_map;
static struct memory_stats stats;

struct memory_stats memory_stats(void) {
    return stats;
}

bool memory_init(const struct memory_region *usable, size_t count, uintptr_t hhdm) {
    if (regions || !usable || hhdm % PAGE_SIZE)
        return false;

    /* Validate all intervals before writing the first descriptor. */
    for (size_t i = 0; i < count; ++i) {
        uint64_t base = usable[i].base, length = usable[i].length;
        if (length > UINTPTR_MAX - hhdm || base > UINTPTR_MAX - hhdm - length)
            return false;
        for (size_t j = 0; j < i; ++j) {
            if (length && usable[j].length && base < usable[j].base + usable[j].length &&
                usable[j].base < base + length)
                return false;
        }
    }

    direct_map = hhdm;
    for (size_t i = 0; i < count; ++i) {
        uint64_t base = usable[i].base, length = usable[i].length;
        if (length < 2 * PAGE_SIZE)
            continue;
        uint64_t start = ((base + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;
        /* Physical address zero doubles as the allocation failure value. */
        if (!start)
            start = PAGE_SIZE;
        size_t pages = (base + length - start) / PAGE_SIZE;
        size_t metadata = (sizeof(struct region) + pages + PAGE_SIZE - 1) / PAGE_SIZE;
        if (pages <= metadata)
            continue;

        struct region *r = (struct region *)(hhdm + start);
        r->next = regions;
        r->base = start + metadata * PAGE_SIZE;
        r->count = pages - metadata;
        r->hint = 0;
        memset(r->state, FREE, r->count);
        stats.total_pages += r->count;
        regions = r;
    }
    stats.free_pages = stats.total_pages;
    return regions != NULL;
}

static uint64_t reserve(size_t count, enum frame owner) {
    if (!count || count > stats.free_pages)
        return 0;
    for (struct region *r = regions; r; r = r->next) {
        if (count > r->count - r->hint)
            continue;
        size_t run = 0;
        for (size_t i = r->hint; i < r->count; ++i) {
            if (r->state[i] != FREE) {
                run = 0;
                continue;
            }
            if (++run < count)
                continue;
            size_t first = i + 1 - count;
            r->state[first] = owner;
            memset(&r->state[first + 1], TAIL, count - 1);
            while (r->hint < r->count && r->state[r->hint] != FREE)
                ++r->hint;
            stats.free_pages -= count;
            return r->base + first * PAGE_SIZE;
        }
    }
    return 0;
}

/* A three-page allocation looks like PAGES, TAIL, TAIL. Check the next
 * marker too, so freeing only the first two pages cannot strand a tail. */
static struct region *find_run(uint64_t base, size_t count, enum frame owner) {
    if (!count || base % PAGE_SIZE)
        return NULL;

    for (struct region *r = regions; r; r = r->next) {
        if (base < r->base)
            continue;
        size_t first = (base - r->base) / PAGE_SIZE;
        if (first >= r->count || count > r->count - first || r->state[first] != owner)
            continue;
        size_t end = first + count;
        for (size_t i = first + 1; i < end; ++i)
            if (r->state[i] != TAIL)
                return NULL;
        if (end == r->count || r->state[end] != TAIL)
            return r;
    }
    return NULL;
}

static bool release(uint64_t base, size_t count, enum frame owner) {
    struct region *r = find_run(base, count, owner);
    if (!r)
        return false;
    size_t first = (base - r->base) / PAGE_SIZE;
    memset(&r->state[first], FREE, count);
    if (first < r->hint)
        r->hint = first;
    stats.free_pages += count;
    return true;
}

uint64_t page_alloc(size_t count) {
    return reserve(count, PAGES);
}

bool page_free(uint64_t base, size_t count) {
    return release(base, count, PAGES);
}

/* One heap arena owns one contiguous run. Within it, adjacent blocks can be
 * merged without extra free-list links. A completely empty arena is released. */
enum { ALIGNMENT = 16 };

struct arena {
    struct arena *next;
    size_t pages;
};

struct block {
    size_t room;
    size_t requested;  /* zero for a free block */
};

_Static_assert(sizeof(struct arena) == ALIGNMENT && sizeof(struct block) == ALIGNMENT,
               "aligned heap headers require a 64-bit target");

static struct arena *arenas;

static uintptr_t arena_end(const struct arena *a) {
    return (uintptr_t)a + a->pages * PAGE_SIZE;
}

static bool valid_block(const struct block *b, uintptr_t end) {
    size_t remaining = end - (uintptr_t)b;
    return remaining >= sizeof(*b) && b->room <= remaining - sizeof(*b) &&
           b->room && b->room % ALIGNMENT == 0 && b->requested <= b->room;
}

static struct block *after(struct block *b) {
    return (struct block *)((uintptr_t)(b + 1) + b->room);
}

static struct block *get_block(size_t room) {
    for (struct arena *a = arenas; a; a = a->next) {
        uintptr_t end = arena_end(a);
        for (struct block *b = (struct block *)(a + 1); (uintptr_t)b < end; b = after(b)) {
            if (!valid_block(b, end))
                return NULL;
            if (!b->requested && b->room >= room)
                return b;
        }
    }
    size_t overhead = sizeof(struct arena) + sizeof(struct block);
    size_t pages = (room + overhead + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t physical = reserve(pages, HEAP);
    if (!physical)
        return NULL;
    struct arena *a = (struct arena *)(direct_map + physical);
    *a = (struct arena){ .next = arenas, .pages = pages };
    arenas = a;
    stats.heap_reserved += pages * PAGE_SIZE;
    struct block *b = (struct block *)(a + 1);
    *b = (struct block){ .room = pages * PAGE_SIZE - overhead };
    return b;
}

void *kmalloc(size_t bytes) {
    if (!bytes || bytes > SIZE_MAX - ALIGNMENT - sizeof(struct arena) - sizeof(struct block) - PAGE_SIZE)
        return NULL;
    size_t room = (bytes + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    struct block *b = get_block(room);
    if (!b)
        return NULL;
    /* A split needs space for another header and one usable payload.
     * Keep smaller leftovers as unused space in this block. */
    if (b->room - room >= sizeof(*b) + ALIGNMENT) {
        size_t remainder = b->room - room - sizeof(*b);
        b->room = room;
        *after(b) = (struct block){ .room = remainder };
    }
    b->requested = bytes;
    stats.heap_bytes += bytes;
    if (stats.heap_bytes > stats.heap_peak)
        stats.heap_peak = stats.heap_bytes;
    return b + 1;
}

bool kfree(void *ptr) {
    if (!ptr)
        return true;

    /* Find an exact payload address. Never trust a header supplied by ptr. */
    for (struct arena **link = &arenas; *link; link = &(*link)->next) {
        struct arena *a = *link;
        uintptr_t end = arena_end(a);
        if ((uintptr_t)ptr < (uintptr_t)(a + 1) || (uintptr_t)ptr >= end)
            continue;
        struct block *prev = NULL;
        for (struct block *b = (struct block *)(a + 1); (uintptr_t)b < end; b = after(b)) {
            if (!valid_block(b, end))
                return false;
            if (b + 1 != ptr) {
                prev = b;
                continue;
            }
            if (!b->requested)
                return false;
            struct block *next = after(b);
            if ((uintptr_t)next < end) {
                if (!valid_block(next, end))
                    return false;
                if (!next->requested)
                    b->room += sizeof(*b) + next->room;
            }
            stats.heap_bytes -= b->requested;
            b->requested = 0;
            if (prev && !prev->requested) {
                prev->room += sizeof(*b) + b->room;
                b = prev;
            }
            if (b == (struct block *)(a + 1) && (uintptr_t)after(b) == end) {
                struct arena *successor = a->next;
                size_t pages = a->pages;
                if (!release((uintptr_t)a - direct_map, pages, HEAP))
                    return false;
                *link = successor;
                stats.heap_reserved -= pages * PAGE_SIZE;
            }
            return true;
        }
        return false;
    }
    return false;
}

/* Recount from the frame markers and block headers independently. This
 * catches disagreements with the counters shown by the System app. */
bool memory_check(void) {
    size_t total = 0, available = 0, heaps = 0;
    for (struct region *r = regions; r; r = r->next) {
        total += r->count;
        size_t first = r->count;
        for (size_t i = 0; i < r->count; ++i) {
            switch (r->state[i]) {
            case FREE:
                if (first == r->count)
                    first = i;
                ++available;
                break;
            case HEAP:
                ++heaps;
                break;
            case PAGES:
                break;
            case TAIL:
                if (!i || r->state[i - 1] == FREE)
                    return false;
                break;
            default:
                return false;
            }
        }
        if (first != r->hint)
            return false;
    }

    size_t bytes = 0, reserved = 0;
    for (struct arena *a = arenas; a; a = a->next) {
        if (!heaps || !find_run((uintptr_t)a - direct_map, a->pages, HEAP))
            return false;
        --heaps;
        reserved += a->pages * PAGE_SIZE;
        bool last_free = false;
        uintptr_t end = arena_end(a);
        for (struct block *b = (struct block *)(a + 1); (uintptr_t)b < end; b = after(b)) {
            if (!valid_block(b, end) || (!b->requested && last_free))
                return false;
            last_free = !b->requested;
            bytes += b->requested;
        }
    }
    return regions && total == stats.total_pages && available == stats.free_pages && !heaps &&
           reserved == stats.heap_reserved && bytes == stats.heap_bytes && bytes <= stats.heap_peak;
}
