#include <yuti/clip.hpp>
#include "shell.h"
#include "events.hpp"
#include "snap.h"
#include "switcher.h"
#include "activity.h"
#include <yuti/scheduler.h>
#include <yuti/clipboard.h>
#include <yuti/log.h>
#include <yuti/terminal.h>
#include <yuti/home.h>

/* Each app has one window. The same handler receives input, paints its
 * client area on DRAW and may veto CLOSE to protect unsaved work. */
const application apps[APP_COUNT] = {
    {"Files", files_ui, 650, 404, 530, 368}, // FILES
    {"Terminal", terminal_ui, 660, 360, 480, 245}, // TERMINAL
    {"Search", search_ui, 650, 428, 510, 325}, // SEARCH
    {"Calculator", calculator_ui, 410, 440, 380, 410}, // CALCULATOR
    {"Notes", notes_ui, 620, 400, 530, 340}, // NOTES
    {"System", system_ui, 560, 412, 510, 390}, // SYSTEM
    {"Settings", settings_ui, 504, 354, 460, 340}, // SETTINGS
    {"Paint", paint_ui, 650, 415, 530, 340} // PAINT
};
window windows[APP_COUNT];
int pointer_x, pointer_y, sensitivity = 1;
bool pointer_down;
/* Back to front, with the focused window last. Minimizing removes a
 * window from this list but leaves its entry in windows[] open. */
static enum app order[APP_COUNT];
static int visible;
static enum app capture = APP_COUNT;
static enum { CONTENT, MOVE, SIZE } operation;
static int grab_x, grab_y;
static bool can_hover, moved;
static rect display;

static constexpr int clamp(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

enum app focused() {
    return visible ? order[visible-1] : APP_COUNT;
}

static rect area(enum app app) {
    rect r = windows[app].frame;
    r.y += TITLE;
    r.h -= TITLE;
    return r;
}

static void unstack(enum app app) {
    if (capture == app) capture = APP_COUNT;
    for (int i = 0; i < visible; ++i)
        if (order[i] == app) {
            --visible;
            for (; i < visible; i++) order[i] = order[i+1];
            return;
        }
}

void launch(enum app app) {
    if (app >= APP_COUNT) return;
    menu_open = clock_open = false;
    window *win = &windows[app];
    if (!win->open) {
        int w = clamp(apps[app].w, apps[app].min_w, width-24);
        int h = clamp(apps[app].h + TITLE, apps[app].min_h + TITLE, height-BAR-DOCK-8);
        int offset = (visible % 4) * 26;
        *win = {};
        win->open = true;
        win->frame = {
            clamp((width-w)/2 + offset, 4, width-w-4),
            clamp((height+BAR-DOCK-h)/2 + offset, BAR+4, height-DOCK-h-4), w,h};
    }
    unstack(app);
    order[visible++] = app;
    win->minimized = false;
    klog("DEBUG", "focus %s", apps[app].name);
}

void open_document(const char *path) {
    if (paint_recognizes(path)) {
        launch(PAINT);
        if (paint_load(path)) klog("DEBUG","drawing opened");
        return;
    }
    launch(NOTES);
    if (notes_load(path)) klog("DEBUG", "document opened");
}

void close_app(enum app app) {
    if (app >= APP_COUNT || !windows[app].open) return;
    if (!apps[app].event(make_event(CLOSE, area(app)))) return;
    unstack(app);
    windows[app].open = false;
    klog("DEBUG", "close %s", apps[app].name);
}

static void minimize(enum app app) {
    unstack(app);
    windows[app].minimized = true;
    klog("DEBUG", "minimize %s", apps[app].name);
}

static void maximize(enum app app) {
    window *win = &windows[app];
    if (win->maximized) win->frame = win->saved;
    else {
        win->saved = win->frame;
        win->frame = rect{4, BAR+4, width-8, height-BAR-DOCK-8};
    }
    win->maximized = !win->maximized;
    klog("DEBUG", "%s %s", win->maximized ? "maximize" : "restore", apps[app].name);
}

bool hovered(rect box) {
    return can_hover && inside(box, pointer_x, pointer_y);
}

void button(rect b, const char *title, bool primary) {
    bool hot = hovered(b);
    round_box(b, 6, primary ? accent : hot ? BORDER : RAISED);
    if (hot && pointer_down) shade(b, 0, 55);
    label(b, BODY, primary ? BG : INK, title);
}

static rect control(rect r, int i) {
    return rect{r.x+r.w-38-34*i, r.y+4, 30, 30};
}

void draw_window(enum app app, rect dirty) {
    window win = windows[app];
    rect r = win.frame, body = area(app);
    bool active = app == focused();
    can_hover = active && !menu_open && !clock_open && !switching();
    round_box(rect{r.x-1,r.y-1,r.w+2,r.h+2}, 11, active ? 0x65584d : BORDER);
    round_box(r, 10, PANEL);
    fill(body, BG);
    circle(r.x+19, r.y+19, 3, active ? accent : DIM);
    text(r.x+33, r.y+11, BOLD, active ? INK : MUTED, apps[app].name);
    for (int i = 0; i < 3; ++i) {
        rect b = control(r,i);
        if (hovered(b)) round_box(b, 6, i ? BORDER : 0x944539);
        int x = b.x+15, y = b.y+15;
        if (!i) {
            line(x-5,y-5,x+5,y+5,INK);
            line(x-5,y+5,x+5,y-5,INK);
        } else if (i == 1) {
            uint32_t ground = hovered(b) ? BORDER : PANEL;
            if (win.maximized) {
                fill(rect{x-3,y-6,10,10},INK);
                fill(rect{x-2,y-5,8,8},ground);
                fill(rect{x-6,y-3,10,10},INK);
                fill(rect{x-5,y-2,8,8},ground);
            } else {
                fill(rect{x-5,y-5,11,11},INK);
                fill(rect{x-4,y-4,9,9},ground);
            }
        } else line(x-5,y+3,x+5,y+3,INK);
    }
    rect client = intersection(body,dirty);
    if (!client.w || !client.h) return;
    {
        const ScopedClip clip_scope(body);
        apps[app].event(make_event(DRAW, body, pointer_x, pointer_y));
    }
    if (!win.maximized)
        for (int i = 4; i <= 10; i += 3)
            line(r.x+r.w-i,r.y+r.h-3,r.x+r.w-3,r.y+r.h-i,DIM);
}

static void repaint(rect dirty) {
    {
        const ScopedClip clip_scope(dirty);
        compose(order,visible,dirty);
        if (capture != APP_COUNT && operation == MOVE && moved) snap_preview(capture);
        can_hover = true;
        panels();
        if (switching()) switch_draw(dirty);
        cursor();
    }
    present(dirty);
}

static void key(input_event k) {
    enum app app = focused();
    /* A make code belongs to the surface which received the initial
     * press. Opening a document must not send typematic Enter to Notes.
     * Keep ordinary repeats inside the same editor, including both Enters. */
    static uint8_t owner[256];
    unsigned target = menu_open ? APP_COUNT+2 : clock_open ? APP_COUNT+1 :
                      app == APP_COUNT ? 0 : (unsigned)app+1;
    if ((unsigned)k.key >= sizeof owner) return;
    if (k.repeat && owner[k.key] != target) return;
    if (!k.repeat) owner[k.key] = target;
    /* Keep an in-progress drag bound to its original window and frame. */
    if (capture != APP_COUNT || k.key == KEY_LALT || k.key == KEY_RALT) return;
    if (k.repeat && (k.mods & MOD_ALT)) return;
    if ((k.mods & MOD_ALT) && k.key == KEY_C) {
        toggle_clock();
        return;
    }
    if (k.mods & MOD_ALT) {
        if (k.key == KEY_LEFT || k.key == KEY_RIGHT || k.key == KEY_UP || k.key == KEY_DOWN) {
            if (!menu_open && !clock_open && app != APP_COUNT)
                snap_key(app,k.key);
            return;
        }
        clock_open = false;
        if (k.ascii >= '1' && k.ascii < '1'+APP_COUNT) launch(static_cast<enum app>(k.ascii-'1'));
        else if (k.key == KEY_TAB) switch_begin(order,visible,(k.mods & MOD_SHIFT) != 0);
        else if (app != APP_COUNT && k.key == KEY_F4) close_app(app);
        else if (app != APP_COUNT && k.key == KEY_M) minimize(app);
        else if (app != APP_COUNT && k.key == KEY_ENTER) maximize(app);
        else if (k.key == KEY_SPACE) menu_open = !menu_open;
        return;
    }
    if ((k.mods & MOD_CTRL) && (k.mods & MOD_SHIFT) && k.key == KEY_ESC) {
        open_tasks();
        return;
    }
    if (menu_open) {
        if (k.key == KEY_ESC) menu_open = false;
        else if (k.ascii >= '1' && k.ascii < '1'+APP_COUNT) launch(static_cast<enum app>(k.ascii-'1'));
        return;
    }
    if ((k.mods & MOD_CTRL) && k.key == KEY_SPACE) launch(SEARCH);
    else if ((k.mods & MOD_CTRL) && (k.mods & MOD_ALT) == 0 && k.key == KEY_T) launch(TERMINAL);
    else if (clock_open) {
        if (!k.repeat || k.key == KEY_LEFT || k.key == KEY_RIGHT || k.key == KEY_UP ||
            k.key == KEY_DOWN || k.key == KEY_PAGE_UP || k.key == KEY_PAGE_DOWN) {
            k.ascii = 0;
            clock_panel(key_event(k));
        }
    } else if (app != APP_COUNT)
        apps[app].event(key_event(k, area(app)));
}

static enum app under_pointer() {
    for (int i = visible-1; i >= 0; --i)
        if (inside(windows[order[i]].frame,pointer_x,pointer_y)) return order[i];
    return APP_COUNT;
}

static void pointer_event(enum app app, enum action action, input_event mouse) {
    auto event = make_event(action, area(app), pointer_x, pointer_y);
    event.mods = mouse.mods;
    event.wheel = mouse.wheel;
    apps[app].event(event);
}

static void click(input_event mouse) {
    if (panel_click()) return;
    enum app app = under_pointer();
    if (app == APP_COUNT) return;
    if (app != focused()) launch(app);
    window win = windows[app];
    rect r = win.frame;
    int x = pointer_x, y = pointer_y;
    if (inside(control(r,0),x,y)) { close_app(app); return; }
    if (inside(control(r,1),x,y)) { maximize(app); return; }
    if (inside(control(r,2),x,y)) { minimize(app); return; }
    moved = false;
    /* Deliver the rest of the gesture here even if the pointer leaves the
     * frame. Paint, for example, needs RELEASE to commit a stroke. */
    capture = app;
    grab_x = x-r.x;
    grab_y = y-r.y;
    if (!win.maximized && grab_y < TITLE) operation = MOVE;
    else if (!win.maximized && grab_x >= r.w-15 && grab_y >= r.h-15) {
        operation = SIZE;
        grab_x = r.w-grab_x;
        grab_y = r.h-grab_y;
    } else {
        operation = CONTENT;
        if (inside(area(app), x, y)) pointer_event(app, CLICK, mouse);
    }
}

static void mouse_event(input_event e) {
    bool was_down = pointer_down;
    pointer_down = (e.buttons & MOUSE_LEFT) != 0;
    pointer_x = clamp(pointer_x + e.dx*sensitivity, 0, width-1);
    pointer_y = clamp(pointer_y + e.dy*sensitivity, 0, height-1);
    if (switching()) {
        switch_pointer(pointer_down && !was_down,e.wheel);
        return;
    }
    if (pointer_down && !was_down) click(e);
    else if (capture != APP_COUNT) {
        enum app app = capture;
        rect *r = &windows[app].frame;
        if (!pointer_down) {
            capture = APP_COUNT;
            if (operation == MOVE && moved) snap_drop(app);
            if (operation == CONTENT) pointer_event(app, RELEASE, e);
            else klog("DEBUG", "%s %s %d,%d %dx%d", operation == MOVE ? "move" : "resize",
                      apps[app].name, r->x,r->y,r->w,r->h);
        } else if (operation == MOVE && (e.dx || e.dy)) {
            if (!moved) snap_detach(app,&grab_x);
            moved = true;
            r->x = clamp(pointer_x-grab_x, 0, width-r->w);
            r->y = clamp(pointer_y-grab_y, BAR, height-DOCK-r->h);
        } else if (operation == SIZE && (e.dx || e.dy)) {
            windows[app].snapped = 0;
            r->w = clamp(pointer_x-r->x+grab_x, apps[app].min_w, width-r->x);
            r->h = clamp(pointer_y-r->y+grab_y, apps[app].min_h+TITLE, height-DOCK-r->y);
        } else if (operation == CONTENT) pointer_event(app, DRAG, e);
    }
    if (e.wheel && !menu_open && !clock_open && focused() != APP_COUNT && under_pointer() == focused())
        pointer_event(focused(), SCROLL, e);
}

/* Start here to follow a keystroke. Drain queued input into the app
 * handlers, then repaint once the batch has settled. Save the old
 * pointer position so a partial repaint can erase the old cursor. */
[[noreturn]] void desktop() {
    display = rect{0,0,width,height};
    pointer_x = width/2;
    pointer_y = height/2;
    clipboard_clear();
    terminal_init();
    home_init();
    restore_preferences(true);
    clock_start();
    if (home_state() != HOME_RAM && home_state() != HOME_RESTORED)
        notify(home_message());
    repaint(display);
    klog("INFO", "desktop ready");
    activity_sample(ticks());
    uint64_t second = ticks()/TICKS_PER_SECOND, tenth = 0;
    for (;;) {
        input_event e;
        int x = pointer_x, y = pointer_y;
        worker_yield();
        bool full = clock_expired();
        while (input_poll(&e)) {
            if (e.type == INPUT_MOUSE) {
                full |= pointer_down || e.buttons || e.wheel || menu_open || clock_open || switching();
                mouse_event(e);
            } else if (switching()) {
                switch_key(e);
                full = true;
            } else if (e.pressed) {
                key(e);
                full = true;
            }
        }
        uint64_t tick = ticks(), now = tick/TICKS_PER_SECOND;
        activity_sample(tick);
        bool dock_changed = animate_dock(tick);
        bool refresh = now != second;
        bool live_stats = windows[SYSTEM].open && !windows[SYSTEM].minimized;
        bool motion = x != pointer_x || y != pointer_y;
        second = now;
        full |= expire_notification(tick) || (refresh && clock_open);
        /* System samples live counters during DRAW. Avoid slicing a digit
         * between two different samples when the pointer moves across it. */
        if (motion && (live_stats || y < BAR || pointer_y < BAR ||
                       y >= height-DOCK || pointer_y >= height-DOCK))
            full = true;
        if (full) repaint(display);
        else {
            /* Hover animation changes pixels in the dock only. The hit
             * rectangles, tooltip and window positions remain stationary. */
            if (dock_changed)
                repaint(rect{width/2-APP_COUNT*28,height-DOCK,APP_COUNT*56,DOCK});
            if (refresh) {
                repaint(rect{0,0,width,BAR});
                if (live_stats) repaint(area(SYSTEM));
            }
            if (motion) {
                /* Hover highlights belong to the focused client and its
                 * title controls. A cursor-sized clip alone can leave rows lit. */
                if (visible) {
                    rect r = windows[focused()].frame;
                    if (inside(r,x,y) || inside(r,pointer_x,pointer_y)) repaint(r);
                }
                repaint(rect{x,y,28,42});
                repaint(rect{pointer_x,pointer_y,28,42});
            }
        }
        /* Only the stopwatch digits need sub-second redraws. */
        if (clock_animating() && tick/(TICKS_PER_SECOND/10) != tenth) {
            tenth = tick/(TICKS_PER_SECOND/10);
            if (!full) {
                rect b = clock_area();
                repaint(rect{b.x+16,b.y+167,b.w-32,37});
            }
        }
        platform_idle();
    }
}
