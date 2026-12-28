#include "switcher.h"
#include <yuti/log.h>

/* Freeze stacking while Alt is held. The frontmost window comes first,
 * then the remaining visible stack, then minimized apps in dock order. */
static enum app choices[APP_COUNT];
static int count, selected;
enum { COLS = 4, CELL = 140, ROW = 100 };

bool switching(void) { return count != 0; }

void switch_begin(const enum app *order, int visible, bool reverse) {
    menu_open = clock_open = false;
    count = 0;
    for (int i = visible; i > 0; --i) choices[count++] = order[i-1];
    for (int i = 0; i < APP_COUNT; ++i)
        if (windows[i].open && windows[i].minimized) choices[count++] = i;
    /* A lone minimized window still needs a way back onto the desktop. */
    if (count == 1 && visible) count = 0;
    if (!count) return;
    selected = reverse ? count-1 : visible ? 1 : 0;
}

static void accept(void) {
    enum app next = choices[selected];
    count = 0;
    if (windows[next].open && focused() != next) launch(next);
}

static int columns(void) { return count < COLS ? count : COLS; }

static struct rect frame(void) {
    int w = columns()*CELL + 26;
    int h = ((count+COLS-1)/COLS)*ROW + 60;
    return (struct rect){(width-w)/2,(height-h)/2,w,h};
}

static struct rect tile(int i) {
    struct rect b = frame();
    int row = i/COLS, n = count-row*COLS;
    if (n > COLS) n = COLS;
    return (struct rect){b.x+(b.w-n*CELL)/2+(i%COLS)*CELL+4,
                         b.y+46+row*ROW,CELL-8,ROW-8};
}

void switch_draw(struct rect dirty) {
    struct rect b = frame();
    shade(dirty,0x09080a,120);
    round_box((struct rect){b.x-1,b.y-1,b.w+2,b.h+2},15,0x685747);
    round_box(b,14,BG);
    char title[48];
    format(title,sizeof title,"Switch to %s",apps[choices[selected]].name);
    if (count == 1) label((struct rect){b.x,b.y,b.w,46},BOLD,INK,"Restore");
    else text(b.x+20,b.y+15,BOLD,INK,title);
    if (columns() >= 3) {
        const char *hint = "Release Alt to switch    Esc to cancel";
        text(b.x+b.w-20-measure(SMALL,hint),b.y+16,SMALL,MUTED,hint);
    }
    for (int i = 0; i < count; ++i) {
        enum app app = choices[i];
        struct rect r = tile(i);
        bool active = selected == i;
        if (active) round_box((struct rect){r.x-2,r.y-2,r.w+4,r.h+4},10,accent);
        round_box(r,8,active ? RAISED : hovered(r) ? BORDER : PANEL);
        icon(app,r.x+r.w/2-16,r.y+9,active ? accent : INK);
        label((struct rect){r.x,r.y+44,r.w,21},BOLD,INK,apps[app].name);
        const char *state = windows[app].minimized ? "Minimized" :
                            app == focused() ? "Current" : "Open";
        label((struct rect){r.x,r.y+65,r.w,18},SMALL,active ? accent : MUTED,state);
    }
}

static void move_by(int amount) {
    selected = (selected+count+amount%count)%count;
}

void switch_key(struct input_event k) {
    if (!k.pressed) {
        if (!(k.mods & MOD_ALT) && (k.key == KEY_LALT || k.key == KEY_RALT)) accept();
        return;
    }
    if (k.repeat) return;
    switch (k.key) {
    case KEY_ESC: count = 0; break;
    case KEY_ENTER: case KEY_NUM_ENTER: accept(); break;
    case KEY_TAB: move_by(k.mods & MOD_SHIFT ? -1 : 1); break;
    case KEY_LEFT: move_by(-1); break;
    case KEY_RIGHT: move_by(1); break;
    case KEY_UP: case KEY_DOWN:
        if (count > COLS) {
            int next = (selected+COLS) % (COLS*2);
            selected = next < count ? next : count-1;
        }
        break;
    default: break;
    }
}

void switch_pointer(bool pressed, int wheel) {
    if (wheel) move_by(-wheel);
    if (!pressed) return;
    for (int i = 0; i < count; ++i) {
        if (inside(tile(i),pointer_x,pointer_y)) {
            selected = i;
            accept();
            return;
        }
    }
    count = 0;
}
