#include <yuti/clip.hpp>
#include "shell.h"

/* Track which parts of the dirty area still need pixels from lower layers.
 * Only the upper corners of a frame are transparent. The client fills the
 * bottom two corners including the resize grip. Leave the entire top strip
 * uncovered so the rounded title and border always have a backdrop. */
static rect opaque(rect r) {
    return rect{r.x, r.y+10, r.w, r.h-10};
}

static bool nonempty(rect r) { return r.w && r.h; }

static rect bounds(rect a, rect b) {
    if (!nonempty(a)) return b;
    if (!nonempty(b)) return a;
    int x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
    int right = a.x+a.w > b.x+b.w ? a.x+a.w : b.x+b.w;
    int bottom = a.y+a.h > b.y+b.h ? a.y+a.h : b.y+b.h;
    return rect{x,y,right-x,bottom-y};
}

/* Disjoint strips prevent double blending. */
static int subtract(rect r, rect cover, rect out[4]) {
    rect b = intersection(r,cover);
    if (!nonempty(b)) {
        out[0] = r;
        return 1;
    }
    int n = 0;
    if (r.y < b.y) out[n++] = rect{r.x,r.y,r.w,b.y-r.y};
    if (b.y+b.h < r.y+r.h)
        out[n++] = rect{r.x,b.y+b.h,r.w,r.y+r.h-b.y-b.h};
    if (r.x < b.x) out[n++] = rect{r.x,b.y,b.x-r.x,b.h};
    if (b.x+b.w < r.x+r.w)
        out[n++] = rect{b.x+b.w,b.y,r.x+r.w-b.x-b.w,b.h};
    return n;
}

static rect extent(rect r, int depth) {
    return rect{r.x-depth,r.y-depth/2,r.w+2*depth,r.h+2*depth};
}

static void shadow(rect r) {
    for (int i = 10; i > 0; --i) {
        rect strips[4];
        int count = subtract(extent(r,i),opaque(r),strips);
        for (int j = 0; j < count; ++j)
            shade(strips[j],0x100d0b,3+(10-i)*2);
    }
}

/* On fragmentation keep a larger region and do a little extra drawing.
 * Never drop exposed pixels or allocate from the frame allocator in DRAW. */
enum { LIMIT = 32 };
static int exclude(rect region[LIMIT], int count, rect cover) {
    for (int i = count-1; i >= 0; --i) {
        rect pieces[4];
        int n = subtract(region[i],cover,pieces);
        if (!n) region[i] = region[--count];
        else if (count+n-1 <= LIMIT) {
            region[i] = pieces[0];
            for (int j = 1; j < n; ++j) region[count++] = pieces[j];
        }
    }
    return count;
}

/* Work out visibility from front to back. Draw in the opposite order
 * so each shadow blends with the finished pixels underneath it. */
void compose(const enum app *order, int count, rect dirty) {
    rect remaining[LIMIT] = {dirty}, clips[APP_COUNT] = {};
    int n = 1;
    for (int i = count-1; i >= 0 && n; --i) {
        rect frame = windows[order[i]].frame;
        rect box = extent(frame,10);
        for (int j = 0; j < n; ++j)
            clips[i] = bounds(clips[i],intersection(remaining[j],box));
        n = exclude(remaining,n,opaque(frame));
    }
    for (int i = 0; i < n; ++i) wallpaper(remaining[i]);
    for (int i = 0; i < count; ++i) {
        if (!nonempty(clips[i])) continue;
        const ScopedClip clip_scope(clips[i]);
        shadow(windows[order[i]].frame);
        /* A single clip per window keeps DRAW a once-per-frame event. */
        draw_window(order[i],clips[i]);
    }
}
