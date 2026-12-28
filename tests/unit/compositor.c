#include "../../desktop/shell.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Use the real renderer and wallpaper with deterministic test clients. */
struct window windows[APP_COUNT];
static int draws;
static const enum app order[] = {FILES, PAINT, SEARCH, NOTES, SETTINGS, SYSTEM, CALCULATOR, TERMINAL};
enum { W = 1280, H = 720 };
static uint32_t expected[H][W];

void draw_window(enum app app, struct rect dirty) {
    (void)dirty;
    ++draws;
    struct rect r = windows[app].frame;
    round_box((struct rect){r.x-1,r.y-1,r.w+2,r.h+2},11,BORDER);
    round_box(r,10,PANEL);
    fill((struct rect){r.x,r.y+TITLE,r.w,r.h-TITLE},BG+0x040909*app);
    text(r.x+7,r.y+11,BODY,INK,"Jupiter");
    icon(app,r.x+11,r.y+TITLE,accent);
}

/* The pre-culling compositor always blended ten complete shadow boxes. */
static void reference(int count, struct rect dirty) {
    wallpaper(dirty);
    for (int i = 0; i < count; ++i) {
        struct rect r = windows[order[i]].frame;
        for (int j = 10; j > 0; --j)
            shade((struct rect){r.x-j,r.y-j/2,r.w+2*j,r.h+2*j},0x100d0b,3+(10-j)*2);
        draw_window(order[i],dirty);
    }
}

static double render(bool optimized, int count, struct rect dirty) {
    /* Start each pass with a different color. If both skip the same
     * pixel, it still shows up in the comparison. */
    fill((struct rect){0,0,W,H},optimized ? 0xdeadbe : 0xc0ffee);
    struct rect old = clip_to(dirty);
    draws = 0;
    clock_t start = clock();
    if (optimized) compose(order,count,dirty);
    else reference(count,dirty);
    double ms = 1000.0*(clock()-start)/CLOCKS_PER_SEC;
    restore_clip(old);
    present(dirty);
    return ms;
}

static void compare(uint32_t *screen, int pitch, int count, struct rect dirty, int limit) {
    double before = render(false,count,dirty);
    for (int y = dirty.y; y < dirty.y+dirty.h; ++y)
        memcpy(expected[y]+dirty.x,screen+y*pitch+dirty.x,dirty.w*sizeof *screen);
    double after = render(true,count,dirty);
    for (int y = dirty.y; y < dirty.y+dirty.h; ++y)
        assert(!memcmp(expected[y]+dirty.x,screen+y*pitch+dirty.x,dirty.w*sizeof *screen));
    if (limit >= 0) assert(draws == limit);
    if (count == APP_COUNT && dirty.w == W && limit == 1)
        printf("compositor: %d -> %d windows, %.3f -> %.3f ms host CPU for one 1280x720 scene\n",
               count,draws,before,after);
}

static unsigned random_coord(unsigned limit) {
    static unsigned seed = 47;
    seed = seed*1664525u + 1013904223u;
    return (seed >> 8) % limit;
}

void test_compositor(uint32_t *screen, int pitch) {
    struct rect full = {0,0,W,H};
    for (int i = 0; i < APP_COUNT; ++i)
        windows[order[i]].frame = (struct rect){100+i*40,90+i*20,610,380};
    windows[TERMINAL].frame = (struct rect){4,40,W-8,H-BAR-DOCK-8};
    compare(screen,pitch,APP_COUNT,full,1);
    compare(screen,pitch,APP_COUNT,(struct rect){1,1,5,5},0);
    compare(screen,pitch,APP_COUNT,(struct rect){4,39,54,26},1);
    /* A pair of upper windows jointly covers the last lower window. */
    windows[FILES].frame = (struct rect){420,130,510,370};
    windows[PAINT].frame = (struct rect){4,40,640,590};
    windows[SEARCH].frame = (struct rect){640,40,630,590};
    compare(screen,pitch,3,full,2);
    for (int k = 0; k < 100; ++k) {
        for (int i = 0; i < APP_COUNT; ++i)
            windows[i].frame = (struct rect){(int)random_coord(W)-40,(int)random_coord(H)-30,
                                              80+random_coord(650),60+random_coord(410)};
        struct rect dirty = {random_coord(W-160),random_coord(H-100),
                             1+random_coord(160),1+random_coord(100)};
        compare(screen,pitch,random_coord(APP_COUNT+1),dirty,-1);
    }
    puts("compositor: reference pixels match across full, covered and partial redraws");
}
