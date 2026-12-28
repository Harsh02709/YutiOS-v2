#include "trap.h"
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>
#include <yuti/platform.h>

extern const uint8_t probe_text[], probe_end[], probe_write[], probe_execute[];
extern const uint8_t probe_guard[], probe_high[], probe_halt[];

struct trial {
    const uint8_t *entry;
    uint64_t vector, error, address;
};

/* Each row starts at a label in assembly/user.asm. A protection test
 * passes only on the expected exception. For page faults (vector 14),
 * the error bits describe the access and CR2 names the faulting address. */
static const struct trial trials[] = {
    {probe_text,    USER_CALL, 0, 0},
    {probe_write,   14, 0x07, VM_PROBE_CODE},
    {probe_execute, 14, 0x15, VM_PROBE_STACK_TOP - 8},
    {probe_guard,   14, 0x04, VM_PROBE_STACK_TOP},
    {probe_high,    14, 0x05, UINT64_C(0xffffffff80000000)},
    {probe_halt,    13, 0, 0}
};
static const struct trial *active;
static uint64_t sample;
static unsigned calls;
static uintptr_t entry_top;
enum { ENTRY_PAGES = 8 };

static uintptr_t user_ip(const uint8_t *label) {
    /* The copied code keeps its offsets even though its base changes. */
    return VM_PROBE_CODE + ((uintptr_t)label - (uintptr_t)probe_text);
}

/* The probe accepts no pointers and has no file or device access. Only
 * resume known calls from its user frame. Unexpected traps go through the
 * normal register dump and panic path, including every ring 0 exception. */
bool probe_trap(struct interrupt_frame *f) {
    if (!active || f->cs != USER_CS || f->ss != USER_SS ||
        (uintptr_t)f != entry_top - sizeof *f ||
        f->rsp < VM_PROBE_STACK_TOP - PAGE_SIZE || f->rsp > VM_PROBE_STACK_TOP ||
        f->vector != active->vector || f->error != active->error)
        return false;

    if (f->vector == USER_CALL) {
        if (f->rip < VM_PROBE_CODE || f->rip >= user_ip(probe_end)) return false;
        if (f->rax == 0 && !calls) {
            f->rax = sample = ticks();
            ++calls;
            return true;
        }
        if (f->rax == 99 && calls == 1) {
            f->rax = UINT64_MAX;
            ++calls;
            return true;
        }
        if (f->rax != 1 || calls != 2 || f->rdi != sample+1) return false;
        ++calls;
    } else {
        uint64_t ip = active->entry == probe_execute ? active->address : user_ip(active->entry);
        if (f->rip != ip) return false;
        if (f->vector == 14) {
            uintptr_t cr2;
            __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
            if (cr2 != active->address) return false;
        }
    }
    active = NULL;
    probe_leave();
}

void user_self_test(void) {
    size_t free = memory_stats().free_pages;
    void *stack = vm_alloc(ENTRY_PAGES);
    if (!stack) panic("user entry stack unavailable");
    entry_top = (uintptr_t)stack + ENTRY_PAGES * PAGE_SIZE;
    user_entry_stack(entry_top);
    for (unsigned i = 0; i < sizeof trials / sizeof *trials; ++i) {
        uint64_t root = vm_probe_create(probe_text,(uintptr_t)probe_end-(uintptr_t)probe_text);
        if (!root) panic("user mappings unavailable");
        active = &trials[i];
        probe_enter(root,user_ip(active->entry),VM_PROBE_STACK_TOP);
        if (active || !vm_probe_destroy(root)) panic("user root recovery failed");
    }
    user_entry_stack(0);
    entry_top = 0;
    if (calls != 3 || !vm_free(stack) || memory_stats().free_pages != free || !memory_check())
        panic("user probe cleanup failed");
    program_self_test();
    klog("INFO","ring 3 probe passed: ticks, rejected call, exit, RX, NX, guard, supervisor, HLT, cleanup");
}
