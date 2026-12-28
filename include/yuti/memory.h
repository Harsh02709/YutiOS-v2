#ifndef YUTI_MEMORY_H
#define YUTI_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
#define PAGE_SIZE 4096u

struct memory_region {
    uint64_t base, length;
};

struct memory_stats {
    size_t total_pages, free_pages;  /* excludes page zero and allocator metadata */
    size_t heap_bytes, heap_reserved, heap_peak;  /* live requests, mapped span, peak requests */
};

/*
 * Initialize once with only bootloader-designated usable RAM, already mapped
 * at hhdm + physical address. The region array is borrowed for this call.
 * Single CPU, non-reentrant. Do not allocate or free in interrupt handlers.
 */
bool memory_init(const struct memory_region *usable, size_t count, uintptr_t hhdm);
struct memory_stats memory_stats(void);
bool memory_check(void);

/* Choose by ownership. Use page_alloc for physical frames and kmalloc
 * for small objects. For a guarded virtual span, see vm_alloc in paging.h. */
/* Uninitialized contiguous physical pages. Release the entire run exactly once. */
uint64_t page_alloc(size_t count);  /* 0 on failure */
bool page_free(uint64_t base, size_t count);

/* Uninitialized, 16-byte aligned. Zero-size and failed requests return NULL. */
void *kmalloc(size_t bytes);
bool kfree(void *ptr);  /* NULL is a no-op. Invalid or already free returns false. */
YUTI_END_DECLS

#endif
