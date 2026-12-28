#include <yuti/graphics.h>
#include <yuti/xpm.h>

enum { W = XPM_WIDTH, H = XPM_HEIGHT };

struct rect image_fit(struct rect b, int zoom) {
    int w = b.w, h = b.h;
    if (w*H > h*W) w = h*W/H;
    else h = w*H/W;
    w *= zoom;
    h *= zoom;
    return (struct rect){b.x+(b.w-w)/2, b.y+(b.h-h)/2, w, h};
}

/* Match the pointer's floor mapping with ceil-rounded display boundaries.
 * This keeps strokes aligned even after a non-integer window resize. */
static int edge(int index, int extent, int cells) {
    return (index*extent + cells-1)/cells;
}

void image_draw(struct rect r, const struct xpm_image *image) {
    fill((struct rect){r.x-1,r.y-1,r.w+2,r.h+2}, BORDER);
    for (int y = 0; y < H; ++y) {
        const uint8_t *row = &image->pixels[y*W];
        int top = edge(y,r.h,H);
        int h = edge(y+1,r.h,H) - top;
        /* Merge adjacent cells of one color into a single fill. A blank
         * canvas takes one fill per row regardless of zoom. */
        for (int x = 0; x < W;) {
            int end = x+1;
            while (end < W && row[end] == row[x]) ++end;
            int left = edge(x,r.w,W);
            fill((struct rect){r.x+left, r.y+top, edge(end,r.w,W)-left, h}, xpm_palette[row[x]]);
            x = end;
        }
    }
}
