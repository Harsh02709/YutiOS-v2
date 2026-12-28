#include "snap.h"

enum edge { LEFT = -1, NONE = 0, RIGHT = 1, TOP = 2 };
enum { GAP = 4, EDGE_WIDTH = 12 };

static enum edge target(void) {
    if (pointer_x < EDGE_WIDTH) return LEFT;
    if (pointer_x >= width - EDGE_WIDTH) return RIGHT;
    if (pointer_y < BAR) return TOP;
    return NONE;
}

/* On narrow displays let wide apps overlap rather than clip their controls.
 * Keep a four-pixel gutter between halves on both odd and even widths. */
static struct rect bounds(enum app app, enum edge side) {
    struct rect r = {GAP, BAR + GAP, width - 2*GAP, height - BAR - DOCK - 2*GAP};
    if (side != TOP) {
        int left = (r.w - GAP) / 2;
        r.w = side == LEFT ? left : r.w - GAP - left;
        if (r.w < apps[app].min_w) r.w = apps[app].min_w;
        if (side == RIGHT) r.x = width - GAP - r.w;
    }
    return r;
}

static void apply(struct window *win, enum edge side, struct rect frame) {
    if (side == TOP) {
        win->maximized = true;
    } else {
        win->snapped = side;
    }
    win->frame = frame;
}

/* From a floating window, try Alt+Left, Alt+Up, then Alt+Down twice.
 * The first Down restores the left half. The second restores free placement. */
void snap_key(enum app app, enum key_code key) {
    struct window *win = &windows[app];
    if (key == KEY_UP) {
        if (!win->maximized) {
            win->saved = win->frame;
            apply(win, TOP, bounds(app, TOP));
        }
        return;
    }
    if (key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT) {
        enum edge side = key == KEY_LEFT ? LEFT : key == KEY_RIGHT ? RIGHT : NONE;
        if (win->maximized) {
            win->frame = win->saved;
            win->maximized = false;
            if (side == NONE) return;
        } else if (side == win->snapped) {
            side = NONE;
        }
        if (side == NONE) {
            if (win->snapped) apply(win, NONE, win->floating);
        } else {
            if (!win->snapped) win->floating = win->frame;
            apply(win, side, bounds(app, side));
        }
    }
}

void snap_detach(enum app app, int *grab_x) {
    struct window *win = &windows[app];
    if (win->snapped) {
        /* Keep the same fractional point along the title under the cursor. */
        *grab_x = *grab_x * win->floating.w / win->frame.w;
        apply(win, NONE, win->floating);
    } else {
        win->floating = win->frame;
    }
}

void snap_preview(enum app app) {
    enum edge side = target();
    if (side == NONE) return;
    struct rect r = bounds(app, side);
    shade(r, accent, 44);
    int x = r.x, y = r.y, right = x + r.w - 1, bottom = y + r.h - 1;
    line(x, y, right, y, accent);
    line(x, bottom, right, bottom, accent);
    line(x, y, x, bottom, accent);
    line(right, y, right, bottom, accent);
}

void snap_drop(enum app app) {
    enum edge side = target();
    if (side == NONE) return;
    struct window *win = &windows[app];
    if (side == TOP) win->saved = win->floating;
    apply(win, side, bounds(app, side));
}
