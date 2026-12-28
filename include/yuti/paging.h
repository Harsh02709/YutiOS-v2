#ifndef YUTI_PAGING_H
#define YUTI_PAGING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
/* Call once after memory_init on the boot CPU. No calls from IRQ handlers. */
void paging_init(uintptr_t hhdm);

/* Zero-filled kernel data pages, virtually contiguous, guarded on both sides.
 * The arena owns the frames. Never pass translations to page_free. */
void *vm_alloc(size_t pages);       /* NULL for zero size or exhaustion */
bool vm_free(void *base);           /* accepts only a live allocation start */
uint64_t vm_translate(const void *address);  /* 0 outside live arena mappings */

/* Each trusted image gets private tables, RX code and a writable NX stack.
 * Create returns a physical PML4 or zero and never switches CR3. Create
 * and destroy only under the original boot CR3, outside IRQ handlers.
 * Stop scheduling a root before destruction. Its address can be reused.
 * No user-supplied binaries. */
#define VM_PROBE_LIMIT     2u
#define VM_PROBE_CODE      UINT64_C(0x400000)
#define VM_PROBE_STACK_TOP UINT64_C(0x404000)
uint64_t vm_probe_create(const void *text, size_t length);
bool vm_probe_destroy(uint64_t root);
YUTI_END_DECLS

#endif
