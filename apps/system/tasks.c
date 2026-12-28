#include "desktop/shell.h"
#include <yuti/log.h>
#include <yuti/memory.h>

/* Applications share the kernel event loop. The window table is the
 * source of truth, including minimized apps. Never invent process IDs. */
static enum app selected = APP_COUNT;

static void activate(enum app app, bool close)
{
    if (app == SYSTEM)
        return;
    if (close) {
        close_app(app);
        if (!windows[app].open) {
            selected = APP_COUNT;
            return;
        }
        /* An app can veto a close. Raise its prompt even if minimized. */
    }
    launch(app);
}

static void resources(struct rect b, int count)
{
    struct memory_stats m = memory_stats();
    size_t used = m.total_pages - m.free_pages;
    char ram[64], running[40];
    format(ram, sizeof ram, "Memory     %zu / %zu KiB", used*4, m.total_pages*4);
    format(running, sizeof running, "%d open   /   %lu s uptime", count, ticks()/TICKS_PER_SECOND);
    text(b.x+26,b.y+64,SMALL,INK,ram);
    text(b.x+b.w-26-measure(SMALL,running),b.y+64,SMALL,MUTED,running);
    struct rect bar = {b.x+26,b.y+86,b.w-52,5};
    round_box(bar,2,BORDER);
    if (m.total_pages) {
        bar.w = (int)(used * bar.w / m.total_pages);
        if (bar.w) round_box(bar,2,accent);
    }
}

void tasks_view(struct ui_event e)
{
    /* If Files closes, Terminal may move up a row. Track its app ID. */
    enum app list[APP_COUNT];
    int count = 0, index = -1;
    for (enum app app = FILES; app < APP_COUNT; ++app) {
        if (!windows[app].open)
            continue;
        if (selected == app)
            index = count;
        list[count++] = app;
    }
    if (!count)
        return;
    if (index < 0)
        index = 0;
    if (e.action == KEY) {
        /* Closing a window can put another app under the selection. */
        if (e.key == KEY_DELETE && e.repeat)
            return;
        if (e.key == KEY_UP)
            index = (index+count-1) % count;
        if (e.key == KEY_DOWN)
            index = (index+1) % count;
        if (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER || e.key == KEY_DELETE) {
            activate(list[index],e.key == KEY_DELETE);
            return;
        }
    }
    selected = list[index];
    struct rect b = e.area;
    if (e.action == DRAW) {
        text(b.x+26,b.y+22,LARGE,INK,"Task Manager");
        resources(b,count);
        text(b.x+26,b.y+b.h-27,SMALL,DIM,"Up / Down   Select        Enter   Switch        Delete   Close");
    }
    /* Keep eight rows and the shortcut hint visible at the minimum size. */
    int step = (b.h-135)/count;
    if (step > 36) step = 36;
    for (int i = 0; i < count; ++i) {
        enum app app = list[i];
        struct rect row = {b.x+16,b.y+101+step*i,b.w-32,step-2};
        int mid = row.y+row.h/2;
        struct rect focus = {row.x+row.w-163,mid-14,84,28};
        struct rect close = {row.x+row.w-73,mid-14,67,28};
        if (e.action == CLICK && inside(row,e.x,e.y)) {
            selected = app;
            if (inside(focus,e.x,e.y))
                activate(app,false);
            else if (inside(close,e.x,e.y))
                activate(app,true);
            return;
        }
        if (e.action != DRAW)
            continue;
        if (selected == app || hovered(row))
            round_box(row,6,PANEL);
        icon(app,row.x+5,mid-16,selected == app ? accent : MUTED);
        text(row.x+46,mid-8,BODY,selected == app ? accent : INK,apps[app].name);
        text(row.x+174,mid-7,SMALL,MUTED,windows[app].minimized ? "Minimized" :
             focused() == app ? "Focused" : "Open");
        if (app != SYSTEM) {
            button(focus,windows[app].minimized ? "Restore" : "Switch",false);
            button(close,"Close",false);
        }
    }
}
