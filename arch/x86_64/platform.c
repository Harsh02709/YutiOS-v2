#include <yuti/platform.h>
#include <yuti/log.h>
#include "io.h"
#include "trap.h"
#include "../../drivers/input/ps2.h"

struct descriptor_ptr {
    uint16_t limit;
    uintptr_t base;
} __attribute__((packed));

struct gate {
    uint16_t low, selector;
    uint8_t ist, attributes;
    uint16_t middle;
    uint32_t high, zero;
};

struct task_state {
    uint32_t reserved;
    uint64_t rsp[3], reserved2, ist[7], reserved3;
    uint16_t reserved4, io_offset;
} __attribute__((packed));

_Static_assert(sizeof(struct gate) == 16, "IDT gate size");
_Static_assert(sizeof(struct task_state) == 104, "TSS layout");

static _Alignas(16) struct task_state tss;

/* On a syscall from ring 3 the CPU needs a trusted stack before it can
 * save the return frame. RSP0 points just past that stack. */
void user_entry_stack(uintptr_t top) {
    tss.rsp[0] = top;
}

extern const uintptr_t vector_table[256];
extern void load_tables(const struct descriptor_ptr *gdtr, const struct descriptor_ptr *idtr);
void dispatch_interrupt(struct interrupt_frame *frame);

static void init_tables(void) {
    /* Kernel code/data, two TSS words, then ring 3 data and long code. */
    static _Alignas(16) uint64_t gdt[7] = {
        0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0, 0,
        0x00cff2000000ffff, 0x00affa000000ffff
    };
    static _Alignas(16) uint8_t fault_stack[16384];
    static _Alignas(16) struct gate idt[256];

    tss.ist[0] = (uintptr_t)(fault_stack + sizeof fault_stack);
    tss.io_offset = sizeof tss;
    uintptr_t base = (uintptr_t)&tss;
    gdt[3] = (sizeof tss - 1) | ((base & 0xffffff) << 16)
           | (UINT64_C(0x89) << 40) | ((base & 0xff000000) << 32);
    gdt[4] = base >> 32;

    for (unsigned i = 0; i < 256; ++i) {
        uintptr_t addr = vector_table[i];
        idt[i] = (struct gate){
            .selector = 8, .attributes = 0x8e, /* present ring 0 interrupt gate */
            .ist = i == 8, /* handle double fault even if RSP is unusable */
            .low = (uint16_t)addr, .middle = (uint16_t)(addr >> 16),
            .high = (uint32_t)(addr >> 32)
        };
    }
    idt[USER_CALL].attributes = 0xee;  /* only gate callable from CPL 3 */
    struct descriptor_ptr gdtr = {sizeof gdt - 1, (uintptr_t)gdt};
    struct descriptor_ptr idtr = {sizeof idt - 1, (uintptr_t)idt};
    load_tables(&gdtr, &idtr);
}

/* Vectors 0..31 belong to CPU exceptions. Route the 16 hardware lines
 * to 32..47, so the keyboard (IRQ1) reaches vector 33 in vectors.asm. */
enum { PIC_MASTER = 0x20, PIC_SLAVE = 0xa0, PIC_BASE = 32, EOI = 0x20 };
static volatile uint64_t counters[16];

static void init_pic(void) {
    /* QEMU PC dual 8259A: edge-triggered, cascade on line 2, 8086 mode. */
    out8(PIC_MASTER, 0x11);
    out8(PIC_SLAVE, 0x11);
    out8(PIC_MASTER + 1, PIC_BASE);
    out8(PIC_SLAVE + 1, PIC_BASE + 8);
    out8(PIC_MASTER + 1, 1 << 2);
    out8(PIC_SLAVE + 1, 2);
    out8(PIC_MASTER + 1, 1);
    out8(PIC_SLAVE + 1, 1);
    out8(PIC_MASTER + 1, 0xff);
    out8(PIC_SLAVE + 1, 0xff);
}

static void init_pit(void) {
    const unsigned divisor = (1193182u + TICKS_PER_SECOND / 2) / TICKS_PER_SECOND;
    out8(0x43, 0x34); /* PIT channel zero, lobyte/hibyte, rate generator */
    out8(0x40, (uint8_t)divisor);
    out8(0x40, (uint8_t)(divisor >> 8));
}

void platform_init(void) {
    __asm__ volatile("cli" ::: "memory");
    init_tables();
    init_pic();
    init_pit();
    struct ps2_devices devices = ps2_init();
    /* Unmask timer and only the input IRQs that initialized. */
    uint8_t master = 1 | (devices.keyboard ? 2 : 0) | (devices.mouse ? 4 : 0);
    out8(PIC_SLAVE + 1, devices.mouse ? 0xef : 0xff);
    out8(PIC_MASTER + 1, (uint8_t)~master);
    klog("INFO", "GDT TSS IDT PIC ready, PIT %u Hz", TICKS_PER_SECOND);
    __asm__ volatile("sti" ::: "memory");
}

static _Noreturn void exception(const struct interrupt_frame *f) {
    uintptr_t cr2;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    klog("ERROR", "rax=%lx rbx=%lx rcx=%lx rdx=%lx", f->rax, f->rbx, f->rcx, f->rdx);
    klog("ERROR", "rsi=%lx rdi=%lx rbp=%lx rsp=%lx", f->rsi, f->rdi, f->rbp, f->rsp);
    klog("ERROR", "r8=%lx r9=%lx r10=%lx r11=%lx", f->r8, f->r9, f->r10, f->r11);
    klog("ERROR", "r12=%lx r13=%lx r14=%lx r15=%lx", f->r12, f->r13, f->r14, f->r15);
    panic("exception vector=%lu error=%lx rip=%lx cs=%lx flags=%lx cr2=%lx",
          f->vector, f->error, f->rip, f->cs, f->flags, cr2);
}

void dispatch_interrupt(struct interrupt_frame *f) {
    /* The saved code selector tells us where execution was interrupted.
     * Only a matching user context can consume a syscall or expected fault. */
    if ((f->vector == USER_CALL || f->vector < PIC_BASE) && f->cs == USER_CS &&
        (probe_trap(f) || program_trap(f))) return;
    if (f->vector < PIC_BASE || f->vector >= PIC_BASE + 16)
        exception(f);

    unsigned irq = (unsigned)f->vector - PIC_BASE;
    if (irq == 7 || irq == 15) {
        uint16_t chip = irq == 7 ? PIC_MASTER : PIC_SLAVE;
        out8(chip, 0x0b); /* query in-service register to detect lost edges */
        if (!(in8(chip) & 0x80)) {
            if (irq == 15)
                out8(PIC_MASTER, EOI); /* acknowledge only the cascade */
            return;
        }
    }
    ++counters[irq];
    if (irq == 1 || irq == 12)
        ps2_interrupt();
    if (irq >= 8)
        out8(PIC_SLAVE, EOI);
    out8(PIC_MASTER, EOI);
    /* A terminated guest abandons this IRQ frame. Acknowledge it first. */
    if (!irq && f->cs == USER_CS) program_tick(f);
}

uint64_t irq_count(unsigned irq) {
    return irq < 16 ? counters[irq] : 0;
}

uint64_t ticks(void) {
    return counters[0];
}

void wait_ticks(uint64_t n) {
    uint64_t start = ticks();
    while (ticks() - start < n)
        __asm__ volatile("hlt" ::: "memory");
}

void platform_idle(void) {
    /* Close the check-to-sleep race. STI defers delivery until after HLT. */
    __asm__ volatile("cli" ::: "memory");
    if (ps2_pending())
        __asm__ volatile("sti" ::: "memory");
    else
        __asm__ volatile("sti; hlt" ::: "memory");
}

_Noreturn void reboot(void) {
    klog("INFO", "Reboot via PCI reset control");
    __asm__ volatile("cli" ::: "memory");
    out8(0xcf9, 0x02);
    out8(0xcf9, 0x06);
    out8(0x64, 0xfe); /* i8042 fallback */
    for (;;)
        __asm__ volatile("hlt");
}

/* QEMU i440FX PIIX4 power management at PCI 00:01.3. The firmware
 * programs PMBASE differently under SeaBIOS and OVMF. */
static uint32_t piix4_config(uint8_t offset) {
    uint32_t address = (1u << 31) | (1u << 11) | (3u << 8) | offset;
    uint32_t data;
    __asm__ volatile("outl %0, %1" :: "a"(address), "Nd"((uint16_t)0xcf8) : "memory");
    __asm__ volatile("inl %1, %0" : "=a"(data) : "Nd"((uint16_t)0xcfc) : "memory");
    return data;
}

_Noreturn void shutdown(void) {
    __asm__ volatile("cli" ::: "memory");
    enum { PMBASE = 0x40, PMREGMISC = 0x80, PM1_CNT = 4, SLP_EN = 1 << 13 };
    uint32_t base = piix4_config(PMBASE);
    if (piix4_config(0) == 0x71138086 && (piix4_config(PMREGMISC) & 1) &&
        (base & 1) && (base & 0xffc0)) {
        uint16_t port = (base & 0xffc0) + PM1_CNT;
        klog("INFO", "Shutdown via QEMU PC ACPI at 0x%x", (unsigned)port);
        /* QEMU PC uses sleep type zero for S5. */
        __asm__ volatile("outw %0, %1" :: "a"((uint16_t)SLP_EN), "Nd"(port));
    } else {
        klog("WARNING", "No enabled PIIX4 PM I/O range, halting");
    }
    for (;;)
        __asm__ volatile("hlt");
}
