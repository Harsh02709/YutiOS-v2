#include <yuti/identity.h>
#include <yuti/graphics.h>

/* A split titanium Y. Each scanline has a lit bevel and a brushed face.
 * The two arms join around the warm internal seam at the shoulder. */
static void band(int left, int right, int y, int shine, bool reverse) {
    int span = right - left;
    if (span < 3) return;
    uint32_t grain = ((uint32_t)y * 1103515245u >> 25) / 6;
    for (int x = left; x < right; ++x) {
        int d = reverse ? right - 1 - x : x - left;
        int v = 62 + shine + (span-d)*91/span + grain;
        uint32_t c = (v+7)*65536 + (v+3)*256 + v;
        if (d <= 1) c = 0xffefd4;
        else if (d >= span-2) c = 0x514943;
        else if (d > span*4/5) c = 0x736964;
        fill((struct rect){x,y,1,1}, c);
    }
}

void splash(void) {
    struct rect full = {0, 0, width, height};
    fill(full, 0);
    int cx = width/2, size = height/4;
    int top = (height-size)/2;
    label((struct rect){0, height/6-18, width, 36}, LARGE, INK, "Yuti OS");
    int credit = height*5/6;
    label((struct rect){0, credit-22, width, 22}, BODY, MUTED, "Created by " YUTI_CREATOR);
    label((struct rect){0, credit+1, width, 20}, SMALL, DIM, YUTI_PROFILE);
    for (int i = 0; i < size; ++i) {
        /* Normalize the scanline to thousandths of the logo height. */
        int t = 1000*i/size;
        int shine = t < 530 ? 68 - t/8 : (t-530)/8;
        int outside = t < 570 ? 499 - t*7/10 : 100;
        int inside = t < 420 ? 283 - t*65/100 : 10;
        int a = size*outside/1000, b = size*inside/1000;
        band(cx-a, cx-b, top+i, shine, false);
        band(cx+b, cx+a, top+i, 68-shine, true);
        if (t > 90 && t < 940) {
            fill((struct rect){cx-b, top+i, 1, 1}, 0xff9636);
            fill((struct rect){cx+b-1, top+i, 1, 1}, 0xffc067);
        }
    }
    present(full);
}
