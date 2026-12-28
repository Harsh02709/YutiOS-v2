#include "shell.h"
#include "motion.h"
#include <yuti/identity.h>
#include <yuti/log.h>
#include <yuti/time.h>

bool menu_open, big_pointer, clock_24 = true;
static char toast[120];
static uint64_t shown_at;
static const struct rect launcher = {0,0,105,BAR};

void notify(const char *message) {
    format(toast,sizeof toast,"%s",message);
    shown_at = ticks();
}

bool expire_notification(uint64_t now) {
    if (!toast[0] || now - shown_at < 2*TICKS_PER_SECOND) return false;
    toast[0] = 0;
    return true;
}

/* Drawing and hit testing share fixed dock slots. Only the artwork
 * moves on hover, so an icon cannot move away from its own pointer. */
static struct rect slot(int i) {
    return (struct rect){width/2-APP_COUNT*28+i*56, height-72, 56, 58};
}

static struct rect row(int i) {
    return (struct rect){18, BAR+17+42*i, 219, 40};
}

static struct rect clock_button(void) {
    return (struct rect){width-190,0,142,BAR};
}

bool panel_click(void) {
    if (hovered(clock_button())) {
        toggle_clock();
        return true;
    }
    if (clock_open) {
        if (hovered(clock_area())) {
            clock_panel((struct ui_event){.action=CLICK,.x=pointer_x,.y=pointer_y});
            return true;
        }
        clock_open = false;
    }
    if (hovered(launcher)) {
        menu_open = !menu_open;
        return true;
    }
    if (menu_open) {
        menu_open = false;
        for (int i = 0; i < APP_COUNT; ++i)
            if (hovered(row(i))) launch(i);
        if (hovered(row(APP_COUNT))) reboot();
        if (hovered(row(APP_COUNT+1))) shutdown();
        return true;
    }
    if (pointer_y < BAR) {
        if (pointer_x >= width-48) launch(SETTINGS);
        return true;
    }
    for (int i = 0; i < APP_COUNT; ++i)
        if (hovered(slot(i))) { launch(i); return true; }
    return false;
}

static void bar(void) {
    fill((struct rect){0,0,width,BAR}, 0x1e1c1c);
    if (hovered(launcher) || menu_open) fill(launcher, RAISED);
    for (int i = 0; i < 3; ++i) {
        line(19+i,10,25+i,18,accent);
        line(31+i,10,25+i,18,accent);
        line(25+i,18,25+i,26,accent);
    }
    text(46,10,BOLD,INK,"Yuti");
    line(86,16,89,19,MUTED);
    line(89,19,92,16,MUTED);
    line(106,10,106,26,BORDER);
    text(124,11,SMALL,INK,focused() == APP_COUNT ? "Desktop" : apps[focused()].name);

    /* The centered credit fits between the app name and clock at 800px. */
    draw_creator((width-creator_width())/2, 10);
    struct rect region = clock_button();
    if (hovered(region) || clock_open) fill(region,RAISED);
    struct rtc_time time;
    char clock[32] = "Clock";
    if (clock_read(&time)) {
        char stamp[16];
        format_time(stamp,sizeof stamp,&time,clock_24,false);
        const char *m = month_name(time.month);
        format(clock,sizeof clock,"%c%c%c %u    %s",m[0],m[1],m[2],time.day,stamp);
    }
    int left = width-56-measure(SMALL,clock);
    text(left,11,SMALL,clock_open ? accent : INK,clock);
    if (alarm_pending()) circle(left-12,18,4,accent);
    struct rect settings = {width-48,0,48,BAR};
    if (hovered(settings)) fill(settings,RAISED);
    for (int i = 0; i < 2; i++) {
        int x = width-33, y = 14+i*8;
        uint32_t c = hovered(settings) ? accent : INK;
        line(x,y,x+16,y,c);
        circle(x+5+i*6,y,2,c);
    }
}

bool dock_motion = true;
static struct lift lifts[APP_COUNT];

static bool hot_slot(int i) {
    return !menu_open && !clock_open && inside(slot(i),pointer_x,pointer_y);
}

bool animate_dock(uint64_t tick) {
    bool changed = false;
    for (int i = 0; i < APP_COUNT; ++i)
        changed |= lift_step(&lifts[i],tick,!pointer_down && hot_slot(i),dock_motion);
    return changed;
}

static void dock(void) {
    struct rect d = {slot(0).x-10,height-76,APP_COUNT*56+20,64};
    round_box((struct rect){d.x-1,d.y-1,d.w+2,d.h+2},17,0x584e45);
    round_box(d,16,0x201e1e);
    for (int i = 0; i < APP_COUNT; ++i) {
        struct rect b = slot(i);
        bool hot = hot_slot(i);
        int rise = lifts[i].offset;
        if (hot) {
            round_box((struct rect){b.x+4,b.y+1-rise/2,48,46},10,pointer_down ? BORDER : RAISED);
            int w = measure(SMALL,apps[i].name)+22;
            struct rect tip = {b.x+28-w/2,d.y-36,w,28};
            round_box(tip,7,BG);
            label(tip,SMALL,INK,apps[i].name);
        }
        bool active = (enum app)i == focused();
        icon(i,b.x+12,b.y+8-rise,hot || active ? accent : INK);
        if (windows[i].open)
            round_box((struct rect){b.x+22,b.y+50,12,3},1,active ? accent : DIM);
    }
}

static void power_row(struct rect item, bool restart) {
    int x = item.x+20, y = item.y+20;
    uint32_t fg = restart ? INK : DANGER;
    uint32_t bg = hovered(item) ? RAISED : BG;
    circle(x,y,9,fg);
    circle(x,y,7,bg);
    if (restart) {
        fill((struct rect){x+3,y-10,8,9},bg);
        fill((struct rect){x+1,y-6,7,2},fg);
        fill((struct rect){x+6,y-11,2,7},fg);
        line(item.x+6,item.y-2,item.x+item.w-6,item.y-2,BORDER);
    } else {
        fill((struct rect){x-4,y-10,9,7},bg);
        round_box((struct rect){x-1,y-11,3,11},1,fg);
    }
    text(item.x+47,item.y+12,BODY,fg,restart ? "Restart" : "Shut down");
}

void panels(void) {
    bar();
    dock();
    if (menu_open) {
        round_box((struct rect){9,BAR+8,237,(APP_COUNT+2)*42+16},11,BG);
        for (int i = 0; i < APP_COUNT+2; i++) {
            struct rect item = row(i);
            if (hovered(item)) round_box(item,6,RAISED);
            if (i < APP_COUNT) {
                char shortcut[12];
                format(shortcut,sizeof shortcut,"Alt+%d",i+1);
                icon(i,item.x+4,item.y+4,accent);
                text(item.x+47,item.y+12,BODY,INK,apps[i].name);
                text(item.x+167,item.y+13,SMALL,DIM,shortcut);
            } else power_row(item,i == APP_COUNT);
        }
    }
    if (clock_open) clock_panel((struct ui_event){.action=DRAW});
    if (*toast) {
        int w = measure(SMALL,toast)+32;
        struct rect b = {clock_open ? (width-w)/2 : width-w-14,clock_open ? height-DOCK-44 : BAR+10,w,38};
        round_box(b,8,RAISED);
        label(b,SMALL,INK,toast);
    }
}

void cursor(void) {
    /* Ink pointer with contrasting outline on both paper and dark chrome. */
    static const char *shape[] = {
        "#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#",
        "#.......#", "#........#", "#.........#", "#..........#", "#...........#",
        "#......#######", "#...#..#", "#..##...#", "#.#  #..#", "##   #...#",
        "#     #..#", "      #..#", "       ##"
    };
    int scale = big_pointer ? 2 : 1;
    for (unsigned y = 0; y < sizeof shape/sizeof *shape; y++)
        for (unsigned x = 0; shape[y][x]; x++)
            if (shape[y][x] != ' ')
                fill((struct rect){pointer_x + (int)x*scale, pointer_y + (int)y*scale,
                                   scale,scale},shape[y][x] == '#' ? INK : 0x151414);
}
