#include "trap.h"
#include <string.h>
#include <yuti/elf.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>
#include <yuti/platform.h>
#include <yuti/pipe.h>
#include <yuti/user.h>

/* A synchronous group of trusted, integer-only ELFs on one CPU. The only
 * preemption point is IRQ0 from CPL 3. No kernel worker can change stacks
 * in this path. Each task owns its lower half, saved GPRs and iret frame. */
enum result { RUNNING, WAITING, EXITED, FAULT, TIMEOUT };
enum { ENTRY_PAGES = 8 };
struct launch {
    struct elf_image image;
    const char *input;
    size_t length;
};
struct metrics { unsigned switches, waits; };
struct outcome {
    enum result result;
    unsigned slices;
    char output[USER_OUTPUT];
};
struct task {
    uint64_t root;
    struct interrupt_frame frame;
    struct outcome report;
    unsigned used;
    uint8_t input[USER_INPUT_MAX];
    size_t length;
};
static struct {
    bool active, piped;
    unsigned count, current, budget, switches, waits;
    struct byte_pipe pipe;
    uintptr_t entry_top;
    struct task tasks[VM_PROBE_LIMIT];
} group;

static bool user_frame(const struct interrupt_frame *f) {
    return f->cs == USER_CS && f->ss == USER_SS &&
           (uintptr_t)f == group.entry_top - sizeof *f;
}

static bool resumable(const struct interrupt_frame *f) {
    return f->rip >= VM_PROBE_CODE && f->rip < VM_PROBE_CODE+PAGE_SIZE &&
           f->rsp >= VM_PROBE_STACK_TOP-PAGE_SIZE && f->rsp <= VM_PROBE_STACK_TOP;
}

/* The only pipe is private to a pair. Task 0 sends, task 1 receives.
 * No user pointer or saved frame is shared with the other address space.
 * A blocked call has already advanced past INT. Finish it in the saved
 * frame before making the task runnable, including on a peer failure. */
static int transfer(unsigned i, uint64_t arg, bool closed) {
    return i == 0 ? pipe_send(&group.pipe,arg,closed) : pipe_receive(&group.pipe,closed);
}

static void wake_peer(bool closed) {
    if (!group.piped) return;
    unsigned other = 1-group.current;
    struct task *peer = &group.tasks[other];
    if (peer->report.result != WAITING) return;
    int result = transfer(other,peer->frame.rdi,closed);
    if (result == PIPE_WAIT) panic("pipe wake without progress");
    peer->frame.rax = (uint64_t)result;
    peer->report.result = RUNNING;
}

/* IRQ0 has already been acknowledged. The common vector epilogue restores
 * the replacement frame and executes iretq. All saved frames originate
 * here or in the ring 0 initializer below, never in user memory. */
static void schedule(struct interrupt_frame *f, enum result state) {
    struct task *prev = &group.tasks[group.current];
    prev->report.result = state;
    if (state != RUNNING && state != WAITING) wake_peer(true);
    for (unsigned offset = 1; offset <= group.count; ++offset) {
        unsigned i = (group.current + offset) % group.count;
        struct task *next = &group.tasks[i];
        if (next->report.result != RUNNING) continue;
        if (i == group.current) return;
        if (state == RUNNING || state == WAITING) {
            prev->frame = *f;
            if (state == WAITING) ++group.waits;
            else ++group.switches;
        }
        group.current = i;
        *f = next->frame;
        /* The entry stack, scheduler and kernel mappings are shared,
         * supervisor-only and pinned until the last task returns. */
        __asm__ volatile("mov %0, %%cr3" :: "r"(next->root) : "memory");
        return;
    }
    if (state == WAITING) panic("pipe has no runnable peer");
    group.active = false;
    probe_leave();
}

void program_tick(struct interrupt_frame *f) {
    /* Charge the task interrupted in user mode. A task blocked on the
     * pipe can spend time waiting without using up its own tick budget. */
    if (!group.active) return;
    if (!user_frame(f)) panic("invalid user timer frame");
    struct task *task = &group.tasks[group.current];
    if (!resumable(f)) schedule(f,FAULT);
    else if (++task->report.slices >= group.budget) schedule(f,TIMEOUT);
    else if (group.count > 1) schedule(f,RUNNING);
}

bool program_trap(struct interrupt_frame *f) {
    if (!group.active || !user_frame(f)) return false;
    /* Never consume a machine check, NMI, double fault or supervisor fault. */
    if (f->vector == 0 || f->vector == 6 || f->vector == 12 ||
        f->vector == 13 || f->vector == 14) {
        schedule(f,FAULT);
        return true;
    }
    if (f->vector != USER_CALL) return false;
    if (!resumable(f)) {
        schedule(f,FAULT);
        return true;
    }
    struct task *task = &group.tasks[group.current];
    /* Match request() in user/runtime.h. RAX holds the call number on
     * entry and its result on return. RDI carries one scalar argument,
     * such as a byte index into the snapshot taken by run(). */
    switch (f->rax) {
    case USER_TICKS:
        f->rax = ticks();
        break;
    case USER_SLICES:
        f->rax = task->report.slices;
        break;
    case USER_READ_BYTE:
        f->rax = f->rdi < task->length ? task->input[f->rdi] : UINT64_MAX;
        break;
    case USER_SEND:
    case USER_RECEIVE: {
        if (!group.piped || (f->rax == USER_SEND) != (group.current == 0)) {
            f->rax = UINT64_MAX;
            break;
        }
        enum result peer = group.tasks[1-group.current].report.result;
        int result = transfer(group.current,f->rdi,peer != RUNNING && peer != WAITING);
        if (result == PIPE_WAIT) {
            /* A full FIFO cannot have a waiting reader and an empty FIFO
             * cannot have a waiting writer. There is always a runnable peer. */
            schedule(f,WAITING);
        } else {
            f->rax = (uint64_t)result;
            if (result != PIPE_END) wake_peer(false);
        }
        break;
    }
    case USER_EXIT:
        schedule(f,f->rdi == 0 ? EXITED : FAULT);
        break;
    case USER_PUTCHAR:
        if (f->rdi < ' ' || f->rdi > '~' || task->used >= USER_OUTPUT-1) {
            schedule(f,FAULT);
            break;
        }
        task->report.output[task->used++] = (char)f->rdi;
        f->rax = 1;
        break;
    default:
        f->rax = UINT64_MAX;
        break;
    }
    return true;
}

/* Allocate every address space before dispatch. Roll back a partial launch
 * without running any task. The group owns one guarded interrupt stack,
 * never switched while a kernel continuation is suspended on it. */
static bool run(const struct launch *jobs, unsigned count, unsigned budget,
                struct outcome *reports, struct metrics *stats, bool piped) {
    if (piped && count != 2) return false;
    if (group.active || !count || count > VM_PROBE_LIMIT || !budget) return false;
    for (unsigned i = 0; i < count; ++i)
        if (jobs[i].length > USER_INPUT_MAX || (jobs[i].length && !jobs[i].input))
            return false;
    size_t free = memory_stats().free_pages;
    void *stack = vm_alloc(ENTRY_PAGES);
    if (!stack) return false;
    group.piped = piped;
    group.budget = budget;
    group.entry_top = (uintptr_t)stack + ENTRY_PAGES*PAGE_SIZE;
    for (unsigned i = 0; i < count; ++i) {
        struct task *task = &group.tasks[i];
        struct elf_image image = jobs[i].image;
        task->root = vm_probe_create(image.text,image.length);
        if (!task->root) break;
        task->length = jobs[i].length;
        if (task->length) memcpy(task->input,jobs[i].input,task->length);
        /* Match the x86-64 C function entry alignment. A normal CALL
         * would have pushed an eight-byte return address here. */
        task->frame = (struct interrupt_frame){
            .rip=image.entry, .cs=USER_CS, .flags=0x202,
            .rsp=VM_PROBE_STACK_TOP-8, .ss=USER_SS
        };
        ++group.count;
    }
    bool ready = group.count == count;
    if (ready) {
        struct task *first = &group.tasks[0];
        user_entry_stack(group.entry_top);
        group.active = true;
        /* This call returns to the kernel caller only after the last
         * runnable task has stopped. See probe_leave in assembly/user.asm. */
        probe_enter(first->root,first->frame.rip,first->frame.rsp);
        user_entry_stack(0);
        if (group.active) panic("user group still active");
        for (unsigned i = 0; i < count; ++i) reports[i] = group.tasks[i].report;
        if (stats) *stats = (struct metrics){group.switches,group.waits};
    }
    /* probe_leave restored the boot CR3. Erase inputs, saved registers,
     * outputs and all private pages before allowing another launch. */
    for (unsigned i = 0; i < group.count; ++i)
        if (!vm_probe_destroy(group.tasks[i].root)) panic("user root recovery failed");
    memset(&group,0,sizeof group);
    memset(stack,0,ENTRY_PAGES*PAGE_SIZE);
    if (!vm_free(stack) || memory_stats().free_pages != free || !memory_check())
        panic("user program cleanup failed");
    return ready;
}

extern const uint8_t _binary_hello_elf_start[], _binary_hello_elf_end[];
extern const uint8_t _binary_wc_elf_start[], _binary_wc_elf_end[];
extern const uint8_t _binary_duet_elf_start[], _binary_duet_elf_end[];

extern const uint8_t _binary_fold_elf_start[], _binary_fold_elf_end[];
extern const uint8_t _binary_letters_elf_start[], _binary_letters_elf_end[];

const char *user_letters(const char *input, size_t length) {
    /* Trace the Terminal 'letters' command or Notes statistics here.
     * Only fold receives the original text. The second job counts the
     * lower-case letters sent over the pipe and produces the reply. */
    static struct outcome reports[2];
    struct launch jobs[2] = {{.input=input,.length=length}};
    size_t fold_size = (uintptr_t)_binary_fold_elf_end - (uintptr_t)_binary_fold_elf_start;
    size_t letters_size = (uintptr_t)_binary_letters_elf_end - (uintptr_t)_binary_letters_elf_start;
    if (!elf_load(_binary_fold_elf_start,fold_size,&jobs[0].image) ||
        !elf_load(_binary_letters_elf_start,letters_size,&jobs[1].image))
        return "Invalid bundled ELF";
    struct metrics stats;
    if (!run(jobs,2,TICKS_PER_SECOND,reports,&stats,true)) return "Program resources unavailable";
    klog("DEBUG","pipe: waits=%u frames recovered",stats.waits);
    if (reports[0].result == TIMEOUT || reports[1].result == TIMEOUT) return "Pipeline timed out";
    if (reports[0].result != EXITED || reports[1].result != EXITED) return "Pipeline failed";
    return reports[1].output;
}

static const char *launch_elf(const uint8_t *start, const uint8_t *end,
                              const char *input, size_t length) {
    static struct outcome report;
    struct launch job = {.input=input, .length=length};
    if (!elf_load(start,(uintptr_t)end-(uintptr_t)start,&job.image))
        return "Invalid bundled ELF";
    if (!run(&job,1,TICKS_PER_SECOND,&report,NULL,false)) return "Program resources unavailable";
    if (report.result == EXITED) {
        klog("DEBUG","user ELF exited, frames recovered");
        return report.output;
    }
    return report.result == TIMEOUT ? "Program timed out" : "Program faulted";
}

const char *user_hello(void) {
    return launch_elf(_binary_hello_elf_start,_binary_hello_elf_end,NULL,0);
}

const char *user_wc(const char *input, size_t length) {
    return launch_elf(_binary_wc_elf_start,_binary_wc_elf_end,input,length);
}

const char *user_duet(void) {
    static char message[USER_OUTPUT];
    struct elf_image image;
    size_t size = (uintptr_t)_binary_duet_elf_end - (uintptr_t)_binary_duet_elf_start;
    if (!elf_load(_binary_duet_elf_start,size,&image)) return "Invalid bundled ELF";
    struct launch jobs[] = {{image,"A",1},{image,"B",1}};
    struct outcome reports[2];
    struct metrics stats;
    if (!run(jobs,2,TICKS_PER_SECOND,reports,&stats,false)) return "Program resources unavailable";
    for (unsigned i = 0; i < 2; ++i) {
        if (reports[i].result == TIMEOUT) return "Duet timed out";
        if (reports[i].result != EXITED || strcmp(reports[i].output,jobs[i].input))
            return "Duet task failed";
    }
    unsigned a = reports[0].slices, b = reports[1].slices;
    klog("DEBUG","duet: PIT switches=%u slices=%u/%u frames recovered",stats.switches,a,b);
    format(message,sizeof message,"Duet %s%s   /   Ring 3   /   PIT switches %u   /   Slices %u + %u",
           reports[0].output,reports[1].output,stats.switches,a,b);
    return message;
}

void program_self_test(void) {
    static const uint8_t invalid[] = {0x0f,0x0b}; /* UD2 */
    static const uint8_t spin[] = {0xeb,0xfe};    /* JMP to self */
    struct launch jobs[] = {
        {.image={spin,sizeof spin,VM_PROBE_CODE}},
        {.image={invalid,sizeof invalid,VM_PROBE_CODE}}
    };
    struct outcome reports[2];
    struct metrics stats;
    /* The first task is preempted. The peer faults. Resume the survivor
     * until its own PIT deadline and reclaim both address spaces. */
    if (!run(jobs,2,2,reports,&stats,false) || !stats.switches ||
        reports[0].result != TIMEOUT || reports[1].result != FAULT)
        panic("user program recovery failed");
    klog("INFO","user program fault and PIT timeout recovered after preemption");

    /* Block a real ELF on an empty pipe while the producer consumes its
     * budget. A closed write end must release the reader with EOF. */
    size_t size = (uintptr_t)_binary_letters_elf_end - (uintptr_t)_binary_letters_elf_start;
    if (!elf_load(_binary_letters_elf_start,size,&jobs[1].image) ||
        !run(jobs,2,5,reports,&stats,true) || stats.waits != 1 ||
        reports[0].result != TIMEOUT || reports[1].result != EXITED ||
        strcmp(reports[1].output,"0 letters, 0 distinct"))
        panic("pipe recovery failed");
    klog("INFO","blocked pipe reader recovered EOF after writer timeout");
}
