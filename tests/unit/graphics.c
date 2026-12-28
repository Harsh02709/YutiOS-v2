#include <assert.h>
#include <limine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yuti/graphics.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>

/* Exercise the kernel renderer, allocator, fonts, icons and wallpaper together.
 * Replace the boot framebuffer, virtual mapping and panic destination. */
enum { STRIDE = 1920 + 23, ROWS = 1080 + 2, LEFT = 5 };
static _Alignas(PAGE_SIZE) uint8_t ram[48 * 1024 * 1024];
static uint32_t framebuffer[ROWS][STRIDE];
static struct limine_framebuffer fb;
static struct rect full;

/* Host tests emulate contiguous mappings with the kernel frame allocator.
 * QEMU tests verify actual guard faults and NX permissions. */
void *vm_alloc(size_t pages) {
    uint64_t address = page_alloc(pages);
    return address ? ram + address : NULL;
}

_Noreturn void panic(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    abort();
}

static uint32_t pixel(int x, int y) {
    return framebuffer[y + 1][x + LEFT];
}

static uint32_t packed(uint32_t rgb) {
    if (fb.red_mask_shift == 16)
        return rgb;
    return (rgb & 255) << 16 | (rgb & 0xff00) | (rgb >> 16);
}

/* Padding around all four edges starts at 0xa5. A renderer that uses
 * the visible width as its row stride writes into that padding. */
static void check_guards(void) {
    for (int y = 0; y < ROWS; ++y)
        for (int x = 0; x < STRIDE; ++x)
            if (!y || y > height || x < LEFT || x >= width + LEFT)
                assert(framebuffer[y][x] == 0xa5a5a5a5);
    assert(memory_check());
}

static void clipping(void) {
    struct display_stats before = display_stats();
    present((struct rect){0,height,20,2});
    present((struct rect){width,0,1,1});
    fill(full, 0x112233);
    assert(pixel(0, 0) == 0xa5a5a5a5);  /* still buffered */
    present((struct rect){-7, -9, width + 20, height + 20});
    struct rect outer = clip_to((struct rect){-4, 7, 12, 10});
    fill(full, 0x4512a4);
    struct rect inner = clip_to((struct rect){3, 14, width, 6});
    fill(full, 0x054321);
    restore_clip(inner);
    fill((struct rect){1, 8, 1, 1}, 0xffffff);
    restore_clip(outer);
    fill((struct rect){width - 1, height - 1, 20, 30}, 0xabc123);
    present((struct rect){-10, 5, 40, 40});
    assert(pixel(width - 1, height - 1) == packed(0x112233));
    present((struct rect){width - 1, height - 1, 4, 4});
    struct display_stats after = display_stats();
    assert(after.regions - before.regions == 3);
    assert(after.pixels - before.pixels == (uint64_t)width*height + 30*40 + 1);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t expected = 0x112233;
            if (x < 8 && y >= 7 && y < 17)
                expected = (x >= 3 && y >= 14) ? 0x054321 : 0x4512a4;
            if (x == 1 && y == 8)
                expected = 0xffffff;
            if (x == width - 1 && y == height - 1)
                expected = 0xabc123;
            assert(pixel(x, y) == packed(expected));
        }
    }
    check_guards();
}

static void shapes(void) {
    fill(full, 0);
    line(9, 9, -3, -3, INK);
    round_box((struct rect){15, 20, 28, 20}, 50, BORDER);
    circle(100, 100, 7, DANGER);
    shade((struct rect){50, 0, 1, 1}, 0xffffff, 128);
    shade((struct rect){51, 0, 1, 1}, 0xffffff, 0);
    shade((struct rect){52, 0, 1, 1}, 0x543210, 255);
    present(full);
    for (int i = 0; i <= 9; ++i)
        assert(pixel(i, i) == packed(INK) && !pixel(i + 1, i));
    assert(!pixel(15, 20) && !pixel(42, 39));
    assert(pixel(15, 29) == packed(BORDER) && pixel(27, 20) == packed(BORDER));
    assert(pixel(100, 100) == packed(DANGER) && pixel(93, 100) == packed(DANGER));
    assert(!pixel(92, 100) && !pixel(93, 93));
    assert(pixel(50, 0) == 0x808080 && !pixel(51, 0) && pixel(52, 0) == packed(0x543210));
}

static int lit(struct rect box) {
    int n = 0;
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x)
            n += pixel(x, y) != 0;
    return n;
}

void test_compositor(uint32_t *screen, int pitch);

static void glyphs(void) {
    fill(full, 0);
    assert(measure(MONO, "Yuti") == 4 * 9);
    assert(measure(BODY, "\1") == measure(BODY, "?"));
    assert(measure(LARGE, "WW") > measure(LARGE, "ii"));
    int total = 0;
    for (int i = SMALL; i <= LARGE; ++i)
        label((struct rect){20, i * 40, 48, 32}, i, INK, "clipped label");
    for (int i = 0; i < APP_COUNT; ++i)
        icon(i, i * 40, 240, accent);
    present(full);
    for (int i = SMALL; i <= LARGE; ++i) {
        int n = lit((struct rect){20, i * 40, 48, 32});
        assert(n > 50);
        total += n;
    }
    for (int i = 0; i < APP_COUNT; ++i) {
        int n = lit((struct rect){i * 40, 240, 32, 32});
        assert(n > 50);
        total += n;
    }
    assert(lit(full) == total);  /* no glyphs outside the label clip */

    /* Compare a full draw and a clip ending at the glyph origin. */
    text(100,320,BODY,INK,"J");
    struct rect old = clip_to((struct rect){199,320,1,32});
    text(200,320,BODY,INK,"J");
    restore_clip(old);
    present(full);
    for (int y = 320; y < 352; ++y)
        assert(pixel(99,y) == pixel(199,y));
}

static void images(void) {
    /* Three isolated marks on a black ground. */
    splash();
    int title = lit((struct rect){width / 2 - 100, height / 6 - 24, 200, 48});
    int mark = lit((struct rect){width / 2 - height / 6, height / 3, height / 3, height / 3});
    int credit = lit((struct rect){width / 2 - 100, height * 5 / 6 - 24, 200, 48});
    assert(title > 100 && mark > 2000 && credit > 100);
    assert(lit(full) == title + mark + credit);

    prepare_wallpaper();
    wallpaper(full);
    present(full);
    int changes = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 1; x < width; ++x)
            changes += pixel(x, y) != pixel(x - 1, y);
    assert(changes > width * height / 5);
    uint32_t sample = pixel(width / 2, height / 2);
    assert(current_wallpaper() == ECLIPSE);
    size_t free_pages = memory_stats().free_pages;
    uint32_t previous = sample;
    for (int i=1; i<=PAPER_COUNT; ++i) {
        enum paper_style style = i % PAPER_COUNT;
        select_wallpaper(style);
        assert(current_wallpaper() == style && memory_stats().free_pages == free_pages);
        wallpaper(full);
        present(full);
        uint32_t now = pixel(width/2,height/2);
        assert(now != previous);
        previous = now;
    }
    assert(previous == sample);
    select_wallpaper(PAPER_COUNT);
    assert(current_wallpaper() == ECLIPSE);
    fill(full, 0);
    struct rect old = clip_to((struct rect){100,90,80,50});
    wallpaper_preview((struct rect){94,85,128,72},MIDNIGHT);
    restore_clip(old);
    present(full);
    assert(lit(full) == 80*50);
    assert(pixel(100,90) && pixel(179,139));
    fill(full, 0xff00ff);
    wallpaper((struct rect){width / 2, height / 2, 1, 1});
    present(full);
    assert(sample != 0xff00ff && pixel(width / 2, height / 2) == sample);
    assert(pixel(width / 2 + 1, height / 2) == 0xff00ff);
    check_guards();
}

static void mode(int w, int h, bool swap) {
    memset(framebuffer, 0xa5, sizeof framebuffer);
    fb = (struct limine_framebuffer){
        .address = &framebuffer[1][LEFT], .width = w, .height = h,
        .pitch = STRIDE * sizeof(uint32_t), .bpp = 32, .memory_model = LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size = 8, .green_mask_size = 8, .blue_mask_size = 8,
        .red_mask_shift = swap ? 0 : 16, .green_mask_shift = 8, .blue_mask_shift = swap ? 16 : 0,
    };
    display_init(&fb);
    assert(width == w && height == h);
    full = (struct rect){0, 0, width, height};
    clipping();
    shapes();
    glyphs();
    images();
    if (w == 1280 && h == 720) test_compositor(fb.address, STRIDE);
    check_guards();
}

int main(void) {
    struct memory_region map = {0, sizeof ram};
    assert(memory_init(&map, 1, (uintptr_t)ram));
    mode(800, 600, false);
    mode(1024, 768, false);
    mode(1280, 720, true);
    mode(1366, 768, true);
    mode(1920, 1080, false);
    puts("graphics: clipped shapes, padded RGB/BGR, text, icons, splash and wallpaper passed");
    return 0;
}
