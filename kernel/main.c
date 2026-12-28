#include <yuti/graphics.h>
#include <yuti/scheduler.h>
#include <limine.h>
#include <string.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>
#include <yuti/platform.h>

/* These objects are the boot protocol. The linker keeps them together so
 * Limine can find each request and supply its response before _start. */
#define BOOT_SECTION(name) __attribute__((used, section(name))) static volatile
BOOT_SECTION(".requests_start") LIMINE_REQUESTS_START_MARKER
BOOT_SECTION(".requests") LIMINE_BASE_REVISION(3)
BOOT_SECTION(".requests") struct limine_framebuffer_request display = {
    .id = LIMINE_FRAMEBUFFER_REQUEST
};
BOOT_SECTION(".requests") struct limine_memmap_request map = {.id = LIMINE_MEMMAP_REQUEST};
BOOT_SECTION(".requests") struct limine_hhdm_request direct = {.id = LIMINE_HHDM_REQUEST};
BOOT_SECTION(".requests_end") LIMINE_REQUESTS_END_MARKER

static void init_memory(void) {
    /* The map lists physical ranges. The higher-half direct map (HHDM)
     * lets the allocator access a frame at offset + physical address.
     * Only USABLE ranges are ours to overwrite at this point in boot. */
    struct memory_region usable[256];
    size_t count = 0;
    if (!map.response || !direct.response) panic("missing map or HHDM");
    for (size_t i = 0; i < map.response->entry_count; i++) {
        const struct limine_memmap_entry *e = map.response->entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE) continue;
        if (count == sizeof usable / sizeof *usable) panic("too many usable regions");
        usable[count++] = (struct memory_region){e->base, e->length};
    }
    if (!memory_init(usable, count, direct.response->offset)) panic("invalid physical map");
    struct memory_stats stats = memory_stats();
    /* Cross a page boundary and check that freeing the only block in
     * this arena returns all its pages to the frame allocator. */
    unsigned char *probe = kmalloc(PAGE_SIZE + 1);
    if (!probe) panic("heap allocation failed");
    memset(probe, 0x5a, PAGE_SIZE + 1);
    if (probe[PAGE_SIZE] != 0x5a || !kfree(probe) || !memory_check() ||
        memory_stats().free_pages != stats.free_pages) panic("heap self-test failed");
    klog("INFO", "memory ready: %zu regions, %zu free pages", count, stats.free_pages);
}

_Noreturn void kernel_main(void) {
    /* Start with serial output so a failure before the first pixel still
     * leaves a trace in QEMU. The boot tests follow these same messages. */
    serial_init();
    klog("INFO", "Yuti OS 0.1.1 kernel entry");
    if (!LIMINE_BASE_REVISION_SUPPORTED) panic("unsupported Limine revision");
    init_memory();
    paging_init(direct.response->offset);
    if (!display.response || !display.response->framebuffer_count) panic("no framebuffer");
    const struct limine_framebuffer *fb = display.response->framebuffers[0];
    klog("INFO", "framebuffer %lux%lux%u pitch=%lu", fb->width, fb->height, fb->bpp, fb->pitch);
    display_init(fb);
    splash();
    klog("INFO", "splash presented");
    platform_init();
    const uint64_t splash_start = ticks();
    /* User programs rely on timer interrupts for their execution budget.
     * Wait for evidence that the interrupt path works before entering them. */
    wait_ticks(2);
    klog("INFO", "timer live, kernel ready");
    user_self_test();
    scheduler_init();
    prepare_wallpaper();
    klog("INFO", "wallpaper ready");
    /* Boot checks and rendering count toward the 5.5-second splash.
     * Sleep on interrupts only for the remaining time. */
    const uint64_t splash_ticks = 5 * TICKS_PER_SECOND + TICKS_PER_SECOND / 2;
    const uint64_t elapsed = ticks() - splash_start;
    if (elapsed < splash_ticks)
        wait_ticks(splash_ticks - elapsed);
    desktop();
}
