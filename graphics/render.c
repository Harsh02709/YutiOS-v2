#include <limine.h>
#include <string.h>
#include <yuti/graphics.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/paging.h>

int width, height;
uint32_t accent = 0xffb36b;
static const struct limine_framebuffer *screen;
static uint32_t *pixels, *paper;
static struct rect clip;

enum { CELL = 32, GLYPHS = 95 };
struct glyph { uint8_t advance, coverage[CELL * CELL]; };
/* scripts/assets.py writes this exact byte layout. The linker exposes
 * the blob below, so even padding between fields would move the image. */
struct resources {
    struct glyph fonts[5][GLYPHS];
    uint8_t icons[APP_COUNT][CELL * CELL];
    uint32_t w, h;
    uint32_t image[];
} __attribute__((packed));
extern const struct resources _binary_assets_bin_start;
#define assets _binary_assets_bin_start

static int min(int a, int b) { return a < b ? a : b; }
static int max(int a, int b) { return a > b ? a : b; }

bool inside(struct rect b, int x, int y) {
    return x >= b.x && x < b.x+b.w && y >= b.y && y < b.y+b.h;
}

struct rect intersection(struct rect a, struct rect b) {
    int x = max(a.x, b.x), y = max(a.y, b.y);
    return (struct rect){x, y, max(0, min(a.x+a.w, b.x+b.w)-x),
                               max(0, min(a.y+a.h, b.y+b.h)-y)};
}

/* Each nested clip can only shrink the drawable area. Save the return
 * value to unwind from a widget to its window and then to the desktop. */
struct rect clip_to(struct rect box) {
    struct rect previous = clip;
    clip = intersection(clip, box);
    return previous;
}

void restore_clip(struct rect previous) { clip = previous; }

static uint32_t *pixel_buffer(void) {
    size_t bytes = (size_t)width * height * sizeof(uint32_t);
    return vm_alloc((bytes + PAGE_SIZE - 1) / PAGE_SIZE);
}

void display_init(const struct limine_framebuffer *fb) {
    if (fb->width < 800 || fb->width > 4096 || fb->height < 600 || fb->height > 2160 ||
        !fb->address || fb->pitch < 4 * fb->width || fb->pitch % 4 ||
        fb->bpp != 32 || fb->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        fb->red_mask_size != 8 || fb->green_mask_size != 8 || fb->blue_mask_size != 8 ||
        fb->red_mask_shift > 24 || fb->green_mask_shift > 24 || fb->blue_mask_shift > 24)
        panic("unsupported framebuffer, need RGB32 800x600 to 4096x2160");
    screen = fb;
    width = fb->width;
    height = fb->height;
    clip = (struct rect){0, 0, width, height};
    pixels = pixel_buffer();
    if (!pixels) panic("backbuffer allocation failed");
}

static void copy_row(uint32_t *dst, const uint32_t *src, size_t count) {
    __asm__ volatile("rep movsl" : "+D"(dst), "+S"(src), "+c"(count) :: "memory");
}

static struct display_stats transfers;

struct display_stats display_stats(void) { return transfers; }

/* The backbuffer packs width pixels per row in 0xRRGGBB order. The
 * display can pad rows and arrange colors differently. Convert here
 * so every drawing primitive can use the same layout. */
void present(struct rect dirty) {
    struct rect b = intersection(clip, dirty);
    if (!b.w || !b.h) return;
    ++transfers.regions;
    transfers.pixels += (uint64_t)b.w * b.h;
    bool direct = screen->red_mask_shift == 16 && screen->green_mask_shift == 8 &&
                  screen->blue_mask_shift == 0;
    for (int y = b.y; y < b.y + b.h; ++y) {
        uint32_t *line = (uint32_t *)((uint8_t *)screen->address + y * screen->pitch);
        const uint32_t *row = pixels + y * width;
        if (direct) copy_row(line + b.x, row + b.x, b.w);
        else for (int x = b.x; x < b.x + b.w; ++x) {
            uint32_t c = row[x];
            line[x] = ((c >> 16) & 255) << screen->red_mask_shift |
                      ((c >> 8) & 255) << screen->green_mask_shift |
                      (c & 255) << screen->blue_mask_shift;
        }
    }
}

static enum paper_style paper_style;

enum paper_style current_wallpaper(void) { return paper_style; }

static uint32_t blend(uint32_t a, uint32_t b, unsigned alpha);

/* Preserve the pencil texture and pick out the warm eclipse rim and reflection.
 * Always sample the original so switching styles never accumulates rounding. */
static uint32_t tint(uint32_t c, enum paper_style style) {
    if (style == ECLIPSE) return c;
    unsigned r = c >> 16, g = (c >> 8) & 255, b = c & 255;
    unsigned light = (r + 2*g + b) >> 2;
    int warmth = (int)r - (int)g - 18;
    uint32_t tone = style == FROST ? blend(0x152c48,0xd4e8f2,light) :
                                     blend(0xc7d5e4,0x101827,light);
    return warmth > 0 ? blend(tone,0xffad60,min(255,warmth*5)) : tone;
}

/* Center-crop with 16.16 bilinear sampling. Full-size rendering writes only
 * the wallpaper cache. A preview respects the current window's dirty clip. */
static void render_paper(uint32_t *dest, struct rect box, struct rect bounds,
                         enum paper_style style) {
    int step = min((assets.w << 16) / box.w, (assets.h << 16) / box.h);
    int x0 = ((assets.w << 16) - box.w * step) / 2;
    int y0 = ((assets.h << 16) - box.h * step) / 2;
    for (int y = bounds.y; y < bounds.y+bounds.h; ++y) {
        int v = y0 + (y-box.y) * step;
        int row = (v >> 16) * assets.w;
        int next = min((v >> 16)+1, assets.h-1) * assets.w;
        for (int x = bounds.x; x < bounds.x+bounds.w; ++x) {
            int u = x0 + (x-box.x) * step, i = u >> 16, j = min(i+1, assets.w-1);
            unsigned fx = (u >> 8) & 255, fy = (v >> 8) & 255;
            uint32_t c = 0;
            for (int s = 0; s <= 16; s += 8) {
                unsigned a = ((assets.image[row+i] >> s) & 255) * (256-fx) +
                             ((assets.image[row+j] >> s) & 255) * fx;
                unsigned b = ((assets.image[next+i] >> s) & 255) * (256-fx) +
                             ((assets.image[next+j] >> s) & 255) * fx;
                c |= ((a * (256-fy) + b * fy) >> 16) << s;
            }
            dest[y * width + x] = tint(c,style);
        }
    }
}

void wallpaper_preview(struct rect area, enum paper_style style) {
    struct rect bounds = intersection(clip,area);
    if (bounds.w && bounds.h && (unsigned)style < PAPER_COUNT)
        render_paper(pixels,area,bounds,style);
}

void select_wallpaper(enum paper_style style) {
    if ((unsigned)style >= PAPER_COUNT || style == paper_style) return;
    struct rect full = {0,0,width,height};
    render_paper(paper,full,full,style);
    paper_style = style;
}

void prepare_wallpaper(void) {
    paper = pixel_buffer();
    if (!paper) panic("wallpaper allocation failed");
    paper_style = PAPER_COUNT;
    select_wallpaper(ECLIPSE);
}

void wallpaper(struct rect dirty) {
    struct rect b = intersection(clip, dirty);
    if (!b.w) return;
    for (int y = b.y; y < b.y+b.h; ++y) {
        int start = y * width + b.x;
        copy_row(pixels + start, paper + start, b.w);
    }
}

static uint32_t blend(uint32_t a, uint32_t b, unsigned alpha) {
    unsigned w = alpha + (alpha >> 7);
    uint32_t rb = ((a & 0xff00ff) * (256-w) + (b & 0xff00ff) * w) & 0xff00ff00;
    uint32_t g = ((a & 0xff00) * (256-w) + (b & 0xff00) * w) & 0xff0000;
    return (rb | g) >> 8;
}

void shade(struct rect area, uint32_t color, unsigned alpha) {
    struct rect b = intersection(clip, area);
    for (int y = b.y; y < b.y+b.h; ++y)
        for (int x = b.x; x < b.x+b.w; ++x) {
            uint32_t *p = &pixels[y*width+x];
            *p = blend(*p, color, alpha);
        }
}

void fill(struct rect area, uint32_t rgb) {
    struct rect b = intersection(clip, area);
    for (int y = b.y; y < b.y+b.h; ++y)
        for (int x = b.x; x < b.x+b.w; ++x)
            pixels[y*width+x] = rgb;
}

void round_box(struct rect b, int radius, uint32_t rgb) {
    int r = min(radius, min(b.w, b.h)/2);
    if (r < 1) { fill(b, rgb); return; }
    fill((struct rect){b.x, b.y+r, b.w, b.h-2*r}, rgb);
    int inset = r;
    for (int i = 0; i < r; i++) {
        int dy = 2*(r-i)-1;
        while (inset > 0) {
            int dx = 2*(r-inset)+1;
            if (dx*dx + dy*dy > 4*r*r) break;
            inset--;
        }
        fill((struct rect){b.x+inset, b.y+i, b.w-2*inset, 1}, rgb);
        fill((struct rect){b.x+inset, b.y+b.h-1-i, b.w-2*inset, 1}, rgb);
    }
}

void circle(int x, int y, int r, uint32_t rgb) {
    round_box((struct rect){x-r, y-r, 2*r+1, 2*r+1}, r, rgb);
}

void line(int x, int y, int x2, int y2, uint32_t rgb) {
    int sx = x < x2 ? 1 : -1, sy = y < y2 ? 1 : -1;
    int dx = (x2-x)*sx, dy = (y-y2)*sy, err = dx+dy;
    for (;;) {
        if (inside(clip, x, y)) pixels[y*width+x] = rgb;
        if (x == x2 && y == y2) return;
        int twice = 2*err;
        if (twice >= dy) { err += dy; x += sx; }
        if (twice <= dx) { err += dx; y += sy; }
    }
}

static void mask(const uint8_t *data, int x, int y, uint32_t color) {
    struct rect b = intersection(clip, (struct rect){x,y,CELL,CELL});
    for (int v = b.y; v < b.y+b.h; v++)
        for (int u = b.x; u < b.x+b.w; u++) {
            unsigned alpha = data[(v-y)*CELL+u-x];
            uint32_t *p = &pixels[v*width+u];
            if (alpha) *p = blend(*p, color, alpha);
        }
}

void icon(enum app app, int x, int y, uint32_t color) {
    mask(assets.icons[app], x, y, color);
}

static const struct glyph *glyph(enum font font, char c) {
    if (c < 32 || c > 126) c = '?';
    return &assets.fonts[font][c-32];
}

int measure(enum font font, const char *s) {
    int w = 0;
    while (*s) w += glyph(font, *s++)->advance;
    return w;
}

void text(int x, int y, enum font font, uint32_t rgb, const char *s) {
    if (y+CELL <= clip.y || y >= clip.y+clip.h) return;
    while (*s && x-1 < clip.x+clip.w) {
        const struct glyph *g = glyph(font, *s++);
        mask(g->coverage, x-1, y, rgb);
        x += g->advance;
    }
}

void label(struct rect b, enum font font, uint32_t rgb, const char *s) {
    static const int heights[] = {13, 15, 15, 14, 24};
    struct rect old = clip_to(b);
    text(b.x + (b.w-measure(font,s))/2, b.y + (b.h-heights[font])/2, font, rgb, s);
    restore_clip(old);
}
