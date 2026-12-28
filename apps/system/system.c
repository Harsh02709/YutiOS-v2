#include "desktop/shell.h"
#include "desktop/activity.h"
#include "preferences.h"
#include <yuti/identity.h>
#include <yuti/fs.h>
#include <yuti/home.h>
#include <yuti/memory.h>
#include <yuti/log.h>
#include <yuti/scheduler.h>

static enum { OVERVIEW, APPLICATIONS, WORKERS, ACTIVITY } view;

void open_tasks(void) {
    view = APPLICATIONS;
    launch(SYSTEM);
}

/* Kernel IDs and application slots are separate namespaces. This view
 * reads a scheduler snapshot and never dispatches any window actions. */
static void workers_view(struct rect b) {
    struct worker_info workers[WORKER_LIMIT];
    size_t count = worker_list(workers);
    int x = b.x+26, right = b.x+b.w-26, y = b.y+98;
    text(x,b.y+22,LARGE,INK,"Kernel workers");
    text(x,b.y+63,BODY,MUTED,"Cooperative scheduler   /   Read only");
    text(x,y,SMALL,DIM,"ID");
    text(x+94,y,SMALL,DIM,"WORKER");
    text(x+202,y,SMALL,DIM,"STATE");
    text(right-measure(SMALL,"SWITCHES"),y,SMALL,DIM,"SWITCHES");
    line(x,y+22,right,y+22,BORDER);
    for (size_t i = 0; i < count; ++i) {
        char id[12], switches[24];
        format(id,sizeof id,"%u",workers[i].id);
        format(switches,sizeof switches,"%lu",workers[i].switches);
        int top = y+32+30*(int)i;
        text(x,top,SMALL,accent,id);
        struct rect previous = clip_to((struct rect){x+94,top,102,22});
        text(x+94,top,BODY,INK,workers[i].name);
        restore_clip(previous);
        text(x+202,top,SMALL,MUTED,workers[i].state);
        text(right-measure(SMALL,switches),top,SMALL,INK,switches);
    }
}

bool system_ui(struct ui_event e) {
    struct rect b = e.area;
    struct rect toggle = {b.x+b.w-166,b.y+17,140,34};
    struct rect workers = {toggle.x-118,toggle.y,110,34};
    if (e.action == CLOSE) {
        view = OVERVIEW;
        return true;
    }
    bool tasks = view == APPLICATIONS || view == WORKERS;
    if (e.action == DRAW) {
        button(toggle,view == OVERVIEW ? "Task Manager" : "Overview",false);
        if (tasks)
            button(workers,view == WORKERS ? "Apps (W)" : "Workers (W)",false);
        else if (view == OVERVIEW)
            button(workers,"Activity (P)",false);
    }
    if (!tasks && ((view == OVERVIEW && e.action == CLICK && inside(workers,e.x,e.y)) ||
                   (e.action == KEY && e.key == KEY_P && !e.repeat))) {
        view = view == ACTIVITY ? OVERVIEW : ACTIVITY;
        return true;
    }
    if (tasks && ((e.action == CLICK && inside(workers,e.x,e.y)) ||
                             (e.action == KEY && e.key == KEY_W))) {
        view = view == WORKERS ? APPLICATIONS : WORKERS;
        return true;
    }
    if ((e.action == CLICK && inside(toggle,e.x,e.y)) ||
        (e.action == KEY && (e.key == KEY_TAB || (view != OVERVIEW && e.key == KEY_ESC)))) {
        view = view == OVERVIEW ? APPLICATIONS : OVERVIEW;
        return true;
    }
    if (view == ACTIVITY) {
        if (e.action == DRAW) activity_draw(b);
        return true;
    }
    if (view == WORKERS) {
        if (e.action == DRAW) workers_view(b);
        return true;
    }
    if (view == APPLICATIONS) {
        tasks_view(e);
        return true;
    }
    if (e.action != DRAW) return true;
    int x = b.x + 26, y = b.y + 22;
    text(x,y,LARGE,INK,"Yuti OS 0.1");
    text(x,y+36,BODY,MUTED,"x86-64   /   Monolithic kernel   /   Single CPU");
    static const char *labels[] = {
        "CPU", "Uptime", "Display", "Free memory", "Heap in use", "RAM volume",
        "Timer IRQs", "Keyboard / mouse", "Dropped events", "Open applications"
    };
    char info[10][80];
    struct memory_stats m = memory_stats();
    int count = 0;
    for (int i=0; i<APP_COUNT; i++) count += windows[i].open;
    cpu_brand(info[0]);
    format(info[1],80,"%lu seconds",ticks()/TICKS_PER_SECOND);
    format(info[2],80,"%d x %d   RGB32",width,height);
    format(info[3],80,"%zu / %zu KiB",m.free_pages*4,m.total_pages*4);
    format(info[4],80,"%zu bytes   (peak %zu)",m.heap_bytes,m.heap_peak);
    format(info[5],80,"%zu / %d entries, %zu bytes",fs_count(),FS_MAX_ENTRIES,fs_bytes());
    format(info[6],80,"%lu",irq_count(0));
    format(info[7],80,"%lu / %lu IRQs",irq_count(1),irq_count(12));
    format(info[8],80,"%lu",input_dropped());
    format(info[9],80,"%d",count);
    int step = b.h >= 408 ? 28 : 26;
    for (int i=0; i<10; i++) {
        int ty = y+78+i*step;
        text(x,ty,BODY,MUTED,labels[i]);
        text(x+170,ty,BODY,i == 3 ? accent : INK,info[i]);
    }
    int credit = y+78+10*step;
    text(x,credit,BODY,MUTED,"Created by");
    draw_creator(x+170,credit);
    return true;
}

/* The palette is one tab stop. Arrow keys change its selected swatch. */
enum preference {
    PREF_NONE = -1, PREF_ACCENT, PREF_POINTER, PREF_SPEED, PREF_CLOCK, PREF_MOTION,
    PREF_PAPER, PREF_LOAD, PREF_SAVE, PREF_SYSTEM, PREF_STORAGE, PREF_COUNT
};
static int selected = PREF_NONE;
static enum { PREFERENCES, STORAGE, WALLPAPER } page;
static bool keyboard_focus;

void open_storage(void) {
    page = STORAGE;
    selected = PREF_STORAGE;
    keyboard_focus = false;
    launch(SETTINGS);
}

static void storage_view(struct ui_event e) {
    struct rect b = e.area;
    struct rect save = {b.x+b.w-178, b.y+b.h-63, 154, 38};
    bool enabled = home_writable() && (fs_home_dirty() || !home_generation() ||
                                       home_state() == HOME_RECOVERED);
    if (enabled && ((e.action == CLICK && inside(save, e.x, e.y)) ||
                    (e.action == KEY && !e.repeat && e.key == KEY_S && (e.mods & MOD_CTRL)))) {
        home_save();
        notify(home_message());
    }
    if (e.action != DRAW) return;
    int x = b.x+24, y = b.y+66, w = b.w-48;
    text(x,b.y+22,LARGE,INK,"Home storage");
    round_box((struct rect){x,y,w,86},10,PANEL);

    // Disk outline and indicator reflect the current device state.
    bool error = !home_writable() && home_state() != HOME_RAM;
    uint32_t color = error ? DANGER : home_writable() ? accent : MUTED;
    round_box((struct rect){x+19,y+28,39,30},5,color);
    round_box((struct rect){x+21,y+30,35,26},3,PANEL);
    fill((struct rect){x+20,y+42,37,2},color);
    circle(x+48,y+50,2,color);
    line(x+26,y+50,x+36,y+50,color);
    text(x+76,y+19,BOLD,INK,home_writable() ? "Home disk   /   2 MiB" :
         error ? "Disk unavailable" : "Temporary storage");
    const char *detail = home_message();
    char latest[64];
    if (home_writable() && home_generation() && home_state() != HOME_RECOVERED) {
        format(latest,sizeof latest,"Snapshot #%u   /   %s",home_generation(),
               fs_home_dirty() ? "Changes in RAM" : "Up to date");
        detail = latest;
    }
    text(x+76,y+48,BODY,color,detail);

    struct home_usage usage = fs_home_usage();
    const char *labels[] = {"Files", "Folders", "Total size"};
    size_t values[] = {usage.files, usage.folders, usage.bytes};
    for (int i=0; i<3; ++i) {
        int col = x+i*w/3;
        char value[24];
        format(value,sizeof value,"%zu%s",values[i],i == 2 ? " B" : "");
        if (i) line(col,y+110,col,y+156,BORDER);
        text(col+16,y+108,SMALL,MUTED,labels[i]);
        text(col+16,y+130,LARGE,INK,value);
    }
    line(x,y+178,x+w-1,y+178,BORDER);
    if (home_writable()) {
        if (enabled) {
            text(x,save.y,SMALL,INK,"Includes saved files in " FS_HOME ".");
            text(x,save.y+23,SMALL,MUTED,"Save in Notes and Paint first.");
            button(save,"Save snapshot",true);
        } else {
            text(x,save.y,BODY,INK,"Your Home files will return on restart.");
            text(x,save.y+25,SMALL,MUTED,"Take a new snapshot after making changes.");
        }
    } else {
        text(x,save.y,BODY,INK,error ? "Disk writes disabled. Changes stay in RAM." :
                                      "Start with make run-home to keep snapshots.");
        text(x,save.y+25,SMALL,MUTED,"Only saved files in " FS_HOME " can be included.");
    }
}

static const uint32_t colors[ACCENTS] = {0xffb36b,0xf09d8b,0xadd5b6,0xc5b9ed};

/* desktop() restores Home before applying a preset at startup. */
void restore_preferences(bool startup) {
    struct preferences value;
    const char *error = preferences_load(&value);
    if (error) {
        if (!startup) notify(error);
        return;
    }
    accent = colors[value.color];
    big_pointer = value.large;
    sensitivity = (int)value.speed;
    clock_24 = value.clock24;
    dock_motion = value.motion;
    select_wallpaper(value.paper);
    if (!startup) notify("Loaded Yuti.prefs from Home");
}

static void store_preferences(void) {
    unsigned i = 0;
    while (i < ACCENTS && colors[i] != accent) ++i;
    struct preferences value = {
        .color = i, .large = big_pointer, .speed = (unsigned)sensitivity,
        .clock24 = clock_24, .motion = dock_motion, .paper = current_wallpaper()
    };
    const char *error = preferences_save(&value);
    if (error) notify(error);
    else notify(home_writable() ? "Saved in Home. Take a snapshot to keep settings." :
                                  "Saved Yuti.prefs in RAM until restart.");
}

static bool navigate(struct ui_event e) {
    if (e.action != KEY || (e.mods & MOD_CTRL)) return false;
    bool back = e.key == KEY_UP || (e.key == KEY_TAB && (e.mods & MOD_SHIFT));
    if (e.key == KEY_ESC) {
        if (page == STORAGE) page = PREFERENCES;
        else selected = PREF_NONE;
    } else if (back || e.key == KEY_TAB || e.key == KEY_DOWN) {
        if (page == STORAGE) selected = PREF_STORAGE;
        else if (selected == PREF_NONE) selected = back ? PREF_STORAGE : PREF_ACCENT;
        else selected = (selected + (back ? -1 : 1) + PREF_COUNT) % PREF_COUNT;
    } else if (e.key == KEY_HOME || e.key == KEY_END) {
        selected = page == STORAGE || e.key == KEY_END ? PREF_STORAGE : PREF_ACCENT;
    } else {
        return false;
    }
    keyboard_focus = selected != PREF_NONE;
    return true;
}

/* Clicks move the tab stop. Draw the outline only for keyboard users. */
static bool control(struct ui_event e, int id, struct rect box, const char *title) {
    if (e.action == DRAW) {
        if (keyboard_focus && selected == id && focused() == SETTINGS) {
            round_box((struct rect){box.x-3,box.y-3,box.w+6,box.h+6},9,accent);
            round_box((struct rect){box.x-1,box.y-1,box.w+2,box.h+2},7,BG);
        }
        if (title) button(box,title,false);
    }
    if (e.action == CLICK && inside(box,e.x,e.y)) {
        selected = id;
        return true;
    }
    if (e.action != KEY || e.repeat || (e.mods & MOD_CTRL) || selected != id)
        return false;
    if (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER || e.key == KEY_SPACE ||
        (id <= PREF_MOTION && (e.key == KEY_LEFT || e.key == KEY_RIGHT))) {
        keyboard_focus = true;
        return true;
    }
    return false;
}

static void wallpaper_view(struct ui_event e) {
    static const char *const names[PAPER_COUNT] = {"Eclipse", "Frost", "Midnight"};
    struct rect b = e.area;
    struct rect back = {b.x+b.w-150,b.y+17,126,34};
    struct rect save = {b.x+b.w-126,b.y+b.h-46,102,32};
    int active = current_wallpaper();
    if (e.action == KEY && !e.repeat) {
        if (e.mods & MOD_CTRL) {
            if (e.key == KEY_S) store_preferences();
            if (e.key == KEY_O) restore_preferences(false);
        } else if (e.key == KEY_ESC || e.key == KEY_ENTER || e.key == KEY_NUM_ENTER) {
            page = PREFERENCES;
            keyboard_focus = true;
        } else if (e.key == KEY_HOME || e.key == KEY_END) {
            select_wallpaper(e.key == KEY_HOME ? ECLIPSE : PAPER_COUNT-1);
        } else if (e.key == KEY_LEFT || e.key == KEY_RIGHT || e.key == KEY_TAB) {
            bool prev = e.key == KEY_LEFT || (e.key == KEY_TAB && (e.mods & MOD_SHIFT));
            select_wallpaper((active + (prev ? -1 : 1) + PAPER_COUNT) % PAPER_COUNT);
        }
        return;
    }
    if (e.action == CLICK) {
        keyboard_focus = false;
        if (inside(back,e.x,e.y)) page = PREFERENCES;
        if (inside(save,e.x,e.y)) store_preferences();
    }
    int w = (b.w - 72) / PAPER_COUNT;
    int limit = 16+(b.h-239)*16/9; /* keep captions clear of the header and footer */
    if (w > limit) w = limit;
    if (w > 290) w = 290;
    int h = (w-16)*9/16 + 51;
    int x = b.x + (b.w - PAPER_COUNT*(w+12) + 12)/2;
    int y = b.y + (b.h-h)/2;
    if (e.action == DRAW) {
        text(b.x+24,b.y+22,LARGE,INK,"Wallpaper");
        button(back,"Preferences",false);
        text(x,y-29,SMALL,MUTED,"Choose a finish for the lake sketch");
        text(x,y+h+15,SMALL,MUTED,"Left / Right   Change       Esc   Back");
        line(b.x+24,save.y-11,b.x+b.w-24,save.y-11,BORDER);
        text(b.x+24,save.y+9,SMALL,MUTED,home_writable() ?
             "Save, then snapshot to keep." : "Home is in RAM until restart.");
        button(save,"Save preset",false);
    }
    for (int i=0; i<PAPER_COUNT; i++) {
        struct rect card = {x+i*(w+12),y,w,h};
        if (e.action == CLICK && inside(card,e.x,e.y)) select_wallpaper(i);
        if (e.action != DRAW) continue;
        if (active == i)
            round_box((struct rect){card.x-2,y-2,w+4,h+4},10,accent);
        round_box(card,8,hovered(card) ? RAISED : PANEL);
        wallpaper_preview((struct rect){card.x+8,y+8,w-16,h-51},i);
        int bottom = y+h-22;
        circle(card.x+19,bottom,7,active == i ? accent : DIM);
        circle(card.x+19,bottom,6,PANEL);
        if (active == i) circle(card.x+19,bottom,4,accent);
        text(card.x+33,bottom-8,BODY,active == i ? accent : INK,names[i]);
    }
}

bool settings_ui(struct ui_event e) {
    if (e.action == CLOSE) {
        page = PREFERENCES;
        keyboard_focus = false;
        selected = PREF_NONE;
        return true;
    }
    if (page == WALLPAPER) {
        wallpaper_view(e);
        return true;
    }
    if (e.action == CLICK) {
        selected = page == STORAGE ? PREF_STORAGE : PREF_NONE;
        keyboard_focus = false;
    }
    if (navigate(e)) return true;
    struct rect b = e.area;
    int tw = page == STORAGE ? 126 : 80;
    struct rect toggle = {b.x+b.w-24-tw,b.y+17,tw,34};
    if (control(e,PREF_STORAGE,toggle,page == STORAGE ? "Preferences" : "Storage")) {
        page = page == STORAGE ? PREFERENCES : STORAGE;
        return true;
    }
    if (page == STORAGE) {
        storage_view(e);
        return true;
    }
    struct rect about = {toggle.x-84,toggle.y,76,34};
    struct rect paper = {about.x-102,toggle.y,94,34};
    if (control(e,PREF_PAPER,paper,"Wallpaper")) {
        page = WALLPAPER;
        return true;
    }
    struct rect save = {b.x+b.w-126,b.y+b.h-46,102,32};
    struct rect load = {save.x-80,save.y,72,32};
    bool shortcut = e.action == KEY && (e.mods & MOD_CTRL) && !e.repeat;
    if (control(e,PREF_SAVE,save,"Save preset") || (shortcut && e.key == KEY_S)) {
        store_preferences();
        return true;
    }
    if (control(e,PREF_LOAD,load,"Load") || (shortcut && e.key == KEY_O)) {
        restore_preferences(false);
        return true;
    }
    if (control(e,PREF_SYSTEM,about,"System")) {
        launch(SYSTEM);
        return true;
    }
    if (e.action == DRAW) {
        text(b.x+24,b.y+22,LARGE,INK,b.w < 482 ? "Options" : "Preferences");
        const char *hint = home_writable() ? "Save, then snapshot to keep." : "Home is in RAM until restart.";
        if (keyboard_focus && focused() == SETTINGS)
            hint = selected == PREF_ACCENT ? "Left / Right   Change color" : "Tab   Move      Enter   Select";
        text(b.x+24,save.y+9,SMALL,MUTED,hint);
    }

    static const char *names[] = {"Accent", "Large pointer", "Mouse speed", "Clock", "Dock motion"};
    const char *choices[] = {"", big_pointer ? "On" : "Off",
                             sensitivity == 1 ? "1x" : "2x", clock_24 ? "24 hours" : "12 hours",
                             dock_motion ? "On" : "Off"};
    for (int i=PREF_ACCENT; i<=PREF_MOTION; i++) {
        int y = b.y+66+i*46;
        if (e.action == DRAW) text(b.x+24,y+9,BODY,INK,names[i]);
        if (i == PREF_ACCENT) {
            int x = b.x+b.w-164;
            struct rect palette = {x-18,y-2,36+38*(ACCENTS-1),36};
            if (control(e,PREF_ACCENT,palette,NULL) && e.action == KEY) {
                int j = 0;
                while (j < ACCENTS && colors[j] != accent) ++j;
                accent = colors[(j + (e.key == KEY_LEFT ? -1 : 1) + ACCENTS) % ACCENTS];
            }
            static const char *swatches[ACCENTS] = {"Amber","Coral","Sage","Lilac"};
            for (int j=0; j<ACCENTS; j++) {
                int cx = x+38*j;
                if (e.action == DRAW) {
                    if (accent == colors[j]) {
                        text(x-90,y+9,BODY,MUTED,swatches[j]);
                        circle(cx,y+16,15,INK);
                    }
                    circle(cx,y+16,13,BG);
                    circle(cx,y+16,11,colors[j]);
                } else if (e.action == CLICK && inside((struct rect){cx-15,y,30,32},e.x,e.y))
                    accent = colors[j];
            }
            continue;
        }
        struct rect choose = {b.x+b.w-158,y,128,34};
        if (control(e,i,choose,choices[i])) {
            if (i == PREF_POINTER) big_pointer = !big_pointer;
            if (i == PREF_SPEED) sensitivity = 3-sensitivity;
            if (i == PREF_CLOCK) clock_24 = !clock_24;
            if (i == PREF_MOTION) dock_motion = !dock_motion;
        }
    }
    return true;
}
