#include <assert.h>
#include <stdio.h>
#include "desktop/snap.h"

int width, height, pointer_x, pointer_y;
uint32_t accent = 0xffb36b;
struct window windows[APP_COUNT];
const struct application apps[APP_COUNT] = {
    [NOTES] = {.min_w = 530, .min_h = 340},
    [CALCULATOR] = {.min_w = 380, .min_h = 410}
};

static struct rect preview;
static int outlines;

void shade(struct rect area, uint32_t color, unsigned alpha) {
    assert(color == accent && alpha > 0 && alpha < 255);
    preview = area;
}

void line(int x, int y, int x2, int y2, uint32_t color) {
    assert(color == accent && x >= 0 && x2 < width && y >= BAR && y2 < height-DOCK);
    ++outlines;
}

static bool same(struct rect a, struct rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void check(enum app app) {
    struct rect r = windows[app].frame;
    assert(r.x >= 0 && r.x + r.w <= width);
    assert(r.y >= BAR && r.y + r.h <= height-DOCK);
    assert(r.w >= apps[app].min_w && r.h >= apps[app].min_h + TITLE);
}

static void keyboard(enum app app) {
    struct window *w = &windows[app];
    struct rect original = w->frame;
    snap_key(app, KEY_DOWN);
    assert(same(original, w->frame));
    snap_key(app, KEY_LEFT);
    check(app);
    struct rect left = w->frame;
    assert(left.x == 4 && left.y == BAR + 4 && left.y + left.h == height-DOCK-4);
    snap_key(app, KEY_RIGHT);
    check(app);
    struct rect right = w->frame;
    assert(right.x + right.w == width-4);
    /* Two outer margins and one gap cost 12 pixels. On small displays
     * the two placements can overlap to keep both toolbars usable. */
    if (width >= apps[app].min_w * 2 + 12)
        assert(left.x + left.w + 4 == right.x);
    else
        assert(left.w == apps[app].min_w && right.w == apps[app].min_w);
    snap_key(app, KEY_UP);
    check(app);
    assert(w->maximized && w->frame.w == width-8);
    snap_key(app, KEY_UP);
    snap_key(app, KEY_DOWN);
    assert(same(w->frame, right) && !w->maximized);
    snap_key(app, KEY_DOWN);
    assert(same(w->frame, original) && !w->snapped);
    snap_key(app, KEY_UP);
    snap_key(app, KEY_LEFT);
    assert(same(w->frame, left) && !w->maximized);
    snap_key(app, KEY_LEFT);
    assert(same(w->frame, original) && !w->snapped);
}

static void mouse(enum app app) {
    struct window *w = &windows[app];
    struct rect original = w->frame;
    int grab = 100;
    snap_detach(app, &grab);
    assert(grab == 100 && same(original, w->frame));
    w->frame.x = 0;
    pointer_x = 0;
    pointer_y = height/2;
    outlines = 0;
    snap_preview(app);
    assert(outlines == 4 && preview.x == 4 && w->frame.x == 0);
    snap_drop(app);
    assert(same(preview, w->frame));
    check(app);

    int tiled_width = w->frame.w;
    snap_detach(app, &grab);
    assert(same(original, w->frame) && !w->snapped);
    assert(grab == 100 * original.w / tiled_width);
    pointer_x = width-1;
    snap_preview(app);
    snap_drop(app);
    assert(same(preview, w->frame) && preview.x + preview.w == width-4);
    check(app);

    snap_detach(app, &grab);
    w->frame.y = BAR;
    pointer_x = width/2;
    pointer_y = 0;
    snap_preview(app);
    snap_drop(app);
    assert(w->maximized && same(preview, w->frame));
    snap_key(app, KEY_DOWN);
    assert(same(original, w->frame) && !w->maximized);

    pointer_y = height/2;
    snap_detach(app, &grab);
    w->frame.x = 45;
    outlines = 0;
    snap_preview(app);
    snap_drop(app);
    assert(!outlines && w->frame.x == 45 && !w->snapped && !w->maximized);
}

int main(void) {
    const int modes[][2] = {{800,600},{1024,768},{1280,720},{1365,768},{1920,1080}};
    for (size_t i = 0; i < sizeof modes/sizeof modes[0]; ++i) {
        width = modes[i][0];
        height = modes[i][1];
        windows[NOTES] = (struct window){.frame = {85, 81, 620, 438}};
        windows[CALCULATOR] = (struct window){.frame = {50, 43, 410, 460}};
        keyboard(NOTES);
        keyboard(CALCULATOR);
        mouse(NOTES);
        mouse(CALCULATOR);
    }
    puts("PASS window snap targets, preview, drag, restore, maximize and minimum sizes");
}
