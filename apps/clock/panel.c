#include "desktop/shell.h"
#include <yuti/fs.h>
#include <yuti/log.h>
#include <yuti/time.h>
#include <yuti/scheduler.h>

/* The popup owns input while visible. Its durations outlive the popup,
 * and only the monotonic tick counter contributes to them. */
enum { WIDTH = 370, HEIGHT = 462, PAD = 17, CONTENT = WIDTH - 2 * PAD };
enum view { CALENDAR, STOPWATCH, COUNTDOWN, ALARM, VIEWS };
static enum view view;
bool clock_open;
static struct timer watch, countdown = {.limit = 5 * 60 * TICKS_PER_SECOND};
static uint64_t splits[3];
static unsigned split_count;
static unsigned year, month, day;
static bool follow_today;

struct rect clock_area(void) {
    return (struct rect){width-WIDTH-12, BAR+10, WIDTH, HEIGHT};
}

/* Only the worker reads CMOS for the desktop. Cooperative dispatch means
 * the UI can copy the entire sample and consume the expiry without a lock. */
static struct rtc_time sample;
static bool available, expired;
static struct wall_alarm alarm;
static bool alarm_notice, ringing;
static int alarm_minute = -1;
static unsigned clock_id;
enum { TIMER_CHANGED = 1 };

static void rearm_clock(void) {
    if (!worker_notify(clock_id,TIMER_CHANGED)) panic("clock unavailable");
}

static void clock_worker(void *unused) {
    (void)unused;
    uint64_t last = ticks()-TICKS_PER_SECOND;
    for (;;) {
        uint64_t now = ticks();
        if (now-last >= TICKS_PER_SECOND) {
            available = rtc_read(&sample) && valid_rtc(&sample);
            if (available && alarm_poll(&alarm,&sample)) ringing = alarm_notice = true;
            last = now;
        }
        if (timer_poll(&countdown,now)) expired = true;
        /* Start/pause/reset can shorten or cancel the current deadline.
         * Retain the CMOS sampling phase on every early wake. */
        uint64_t delay = TICKS_PER_SECOND - (now-last);
        if (countdown.running) {
            uint64_t left = countdown.limit - timer_elapsed(&countdown,now);
            if (left < delay) delay = left;
        }
        if (worker_wait_until(TIMER_CHANGED,now+delay))
            klog("DEBUG","clock deadline updated");
    }
}

void clock_start(void) {
    clock_id = worker_start("Clock",clock_worker,NULL);
    if (!clock_id) panic("could not start clock");
    worker_yield();  /* collect the initial sample before the first repaint */
}

bool clock_read(struct rtc_time *date) {
    if (available) *date = sample;
    return available;
}

static void select_today(void) {
    struct rtc_time date;
    if (clock_read(&date)) {
        year = date.year;
        month = date.month;
        day = date.day;
        follow_today = true;
    }
}

void toggle_clock(void) {
    menu_open = false;
    clock_open = !clock_open;
    if (clock_open && ringing) view = ALARM;
    if (clock_open && (!year || follow_today)) select_today();
    klog("DEBUG", "clock panel %s", clock_open ? "opened" : "closed");
}

bool clock_expired(void) {
    if (!expired && !alarm_notice) return false;
    if (expired) klog("INFO","countdown completed");
    if (alarm_notice) klog("INFO","wall alarm reached");
    notify(expired && alarm_notice ? "Alarm and timer finished" :
           alarm_notice ? "Alarm reached" : "Timer finished");
    expired = alarm_notice = false;
    return true;
}

bool clock_animating(void) {
    return clock_open && view == STOPWATCH && watch.running;
}

/* Quarter sine wave, 6 degrees per step. No floating-point state in the kernel. */
static int dial(int tick, int radius) {
    static const int sine[] = {0,105,208,309,407,500,588,669,743,809,866,914,951,978,995,1000};
    int i = tick % 30;
    int distance = (sine[i > 15 ? 30-i : i]*radius+500)/1000;
    return tick % 60 >= 30 ? -distance : distance;
}

static void face(int x, int y, const struct rtc_time *date) {
    circle(x,y,27,BORDER);
    circle(x,y,26,PANEL);
    for (int i = 0; i < 60; i += 5)
        line(x+dial(i,21),y-dial(i+15,21),x+dial(i,23),y-dial(i+15,23),MUTED);
    int hands[] = {date->hour%12*5+date->minute/12, date->minute, date->second};
    for (int i = 0; i < 3; i++)
        line(x,y,x+dial(hands[i],12+4*i),y-dial(hands[i]+15,12+4*i),i == 2 ? accent : INK);
    circle(x,y,2,accent);
}

static void header(struct rect b) {
    static const char *days[] = {"Monday","Tuesday","Wednesday","Thursday","Friday","Saturday","Sunday"};
    struct rtc_time date;
    if (!clock_read(&date)) {
        text(b.x+PAD,b.y+16,LARGE,INK,"Clock unavailable");
        text(b.x+PAD,b.y+49,SMALL,MUTED,"Stopwatch and timer still work");
        return;
    }
    if (follow_today || !year) {
        year = date.year;
        month = date.month;
        day = date.day;
        follow_today = true;
    }
    char stamp[48];
    format_time(stamp,sizeof stamp,&date,clock_24,true);
    text(b.x+PAD,b.y+15,LARGE,INK,stamp);
    unsigned weekday = (first_weekday(date.year,date.month)+date.day-1)%7;
    format(stamp,sizeof stamp,"%s, %u %s %u",days[weekday],date.day,month_name(date.month),date.year);
    text(b.x+PAD,b.y+48,SMALL,MUTED,stamp);
    face(b.x+b.w-46,b.y+39,&date);
}

/* Enter and the calendar's dot use the same dated file in Home. */
static void note_path(char path[48], unsigned d) {
    format(path,48,FS_HOME "/%04u-%02u-%02u.txt",year,month,d);
}

static void open_day(void) {
    char path[48];
    const struct fs_entry *entry;
    note_path(path,day);
    enum fs_status status = fs_open(path,&entry);
    if (status == FS_NOT_FOUND) status = fs_touch(path);
    else if (status == FS_OK && entry->directory) status = FS_IS_DIR;
    if (status != FS_OK) notify(fs_error(status));
    else open_document(path);
}

static void change_month(int delta) {
    if (!shift_month(&year,&month,delta)) return;
    follow_today = false;
    unsigned last = month_days(year,month);
    if (day > last) day = last;
}

static void move_day(int delta) {
    int next = (int)day + delta;
    int length = month_days(year,month);
    if (next < 1) {
        if (!shift_month(&year,&month,-1)) return;
        next += month_days(year,month);
    } else if (next > length) {
        if (!shift_month(&year,&month,1)) return;
        next -= length;
    }
    follow_today = false;
    day = next;
}

static bool press(struct ui_event e, struct rect box, const char *name, bool primary) {
    if (e.action == DRAW) button(box,name,primary);
    return e.action == CLICK && inside(box,e.x,e.y);
}

static bool arrow(struct ui_event e, int x, int y, int direction) {
    struct rect r = {x,y,30,30};
    if (e.action == DRAW) {
        if (hovered(r)) round_box(r,5,RAISED);
        line(x+15-2*direction,y+10,x+15+3*direction,y+15,INK);
        line(x+15+3*direction,y+15,x+15-2*direction,y+20,INK);
    }
    return e.action == CLICK && inside(r,e.x,e.y);
}

static void calendar(struct ui_event e) {
    const char *week[] = {"Mo","Tu","We","Th","Fr","Sa","Su"};
    int x = e.area.x+PAD, y = e.area.y+128;
    if (!year) {
        if (e.action == DRAW)
            label((struct rect){x,y,CONTENT,250},BODY,MUTED,"Waiting for a valid date");
        return;
    }
    if (e.action == KEY) {
        switch (e.key) {
        case KEY_HOME: select_today(); break;
        case KEY_PAGE_UP: change_month(-1); break;
        case KEY_PAGE_DOWN: change_month(1); break;
        case KEY_LEFT: move_day(-1); break;
        case KEY_RIGHT: move_day(1); break;
        case KEY_UP: move_day(-7); break;
        case KEY_DOWN: move_day(7); break;
        case KEY_ENTER: case KEY_NUM_ENTER: open_day(); break;
        default: break;
        }
        return;
    }
    if (press(e,(struct rect){x+194,y,64,30},"Today",false)) select_today();
    if (arrow(e,x+270,y,-1)) change_month(-1);
    if (arrow(e,x+306,y,1)) change_month(1);
    char title[48], path[48];
    const struct fs_entry *file;
    if (e.action == DRAW) {
        format(title,sizeof title,"%s %u",month_name(month),year);
        text(x+4,y+7,BOLD,INK,title);
        for (int col = 0; col < 7; col++)
            label((struct rect){x+col*48,y+37,48,24},SMALL,DIM,week[col]);
    }
    struct rtc_time date;
    bool current = clock_read(&date) && year == date.year && month == date.month;
    unsigned first = first_weekday(year,month);
    unsigned last = month_days(year,month);
    for (unsigned d = 1; d <= last; d++) {
        int i = first+d-1;
        struct rect cell = {x+(i%7)*48,y+64+(i/7)*35,48,35};
        if (e.action == CLICK && inside(cell,e.x,e.y)) {
            day = d;
            follow_today = false;
        }
        if (e.action != DRAW) continue;
        bool selected = day == d, is_today = current && date.day == d;
        int cx = cell.x+24, cy = cell.y+17;
        if (selected || hovered(cell)) circle(cx,cy,16,selected ? accent : RAISED);
        format(title,sizeof title,"%u",d);
        label(cell,BODY,selected ? BG : is_today ? accent : INK,title);
        note_path(path,d);
        if (fs_open(path,&file) == FS_OK && !file->directory)
            circle(cx,cy+11,1,selected ? BG : accent);
    }
    note_path(path,day);
    bool exists = fs_open(path,&file) == FS_OK;
    if (e.action == DRAW) {
        line(x,y+278,x+CONTENT,y+278,BORDER);
        format(title,sizeof title,"%u %s %u",day,month_name(month),year);
        text(x+4,y+294,BODY,MUTED,title);
    }
    if (press(e,(struct rect){x+224,y+286,112,32},exists ? "Open note" : "New note",false))
        open_day();
}

static void duration(char *out, size_t size, uint64_t value, bool tenths) {
    uint64_t seconds = value / TICKS_PER_SECOND;
    if (!tenths && value % TICKS_PER_SECOND) ++seconds;
    if (tenths)
        format(out,size,"%02lu:%02lu:%02lu.%lu",seconds/3600,seconds/60%60,seconds%60,
               value%TICKS_PER_SECOND*10/TICKS_PER_SECOND);
    else
        format(out,size,"%02lu:%02lu:%02lu",seconds/3600,seconds/60%60,seconds%60);
}

static void add_split(uint64_t now) {
    if (!watch.running) return;
    splits[2] = splits[1];
    splits[1] = splits[0];
    splits[0] = timer_elapsed(&watch,now);
    ++split_count;
}

static void set_seconds(int seconds) {
    if (countdown.running) return;
    if (seconds < 1) seconds = 1;
    if (seconds > 86399) seconds = 86399;
    timer_reset(&countdown,(uint64_t)seconds*TICKS_PER_SECOND);
}

static void timer_view(struct ui_event e) {
    int x = e.area.x+PAD, y = e.area.y+128;
    bool stopwatch = view == STOPWATCH;
    struct timer *t = stopwatch ? &watch : &countdown;
    uint64_t now = ticks(), elapsed = timer_elapsed(t,now);
    bool done = !stopwatch && elapsed == t->limit;
    char s[40];
    if (e.action == DRAW) {
        const char *status = stopwatch ? "Elapsed time" : done ? "Time is up" : "Time remaining";
        label((struct rect){x,y+5,CONTENT,30},BODY,MUTED,status);
        duration(s,sizeof s,stopwatch ? elapsed : t->limit-elapsed,stopwatch);
        label((struct rect){x,y+39,CONTENT,37},LARGE,INK,s);
        if (stopwatch) {
            line(x,y+94,x+CONTENT,y+94,BORDER);
            for (unsigned i = 0; i < 3 && i < split_count; ++i) {
                format(s,sizeof s,"Split %u",split_count-i);
                text(x+12,y+114+34*i,SMALL,MUTED,s);
                duration(s,sizeof s,splits[i],true);
                text(x+CONTENT-12-measure(MONO,s),y+114+34*i,MONO,INK,s);
            }
        } else {
            struct rect track = {x+8,y+93,CONTENT-16,5};
            round_box(track,2,BORDER);
            track.w = (t->limit-elapsed)*track.w/t->limit;
            if (track.w) round_box(track,2,accent);
        }
        label((struct rect){x,y+275,CONTENT,38},SMALL,MUTED,stopwatch ?
              "Space   Start / pause      L   Split      R   Reset" :
              "Space   Start / pause      R   Reset");
    }
    bool key = e.action == KEY;
    if (stopwatch) {
        struct rect split = {x+116,y+225,104,38};
        if (t->running) {
            if (press(e,split,"Split",false) || (key && e.key == KEY_L)) add_split(now);
        } else if (e.action == DRAW) label(split,BODY,DIM,"Split");
    } else if (!t->running) {
        static const char *adjust[] = {"-1 min","-1 sec","+1 sec","+1 min"};
        static const int delta[] = {-60,-1,1,60};
        static const char *presets[] = {"5 sec","1 min","5 min","25 min"};
        static const int seconds[] = {5,60,300,1500};
        int limit = t->limit/TICKS_PER_SECOND;
        for (int i = 0; i < 4; ++i) {
            struct rect r = {x+86*i,y+122,78,33};
            if (press(e,r,adjust[i],false)) set_seconds(limit+delta[i]);
            r.y += 44;
            if (press(e,r,presets[i],false)) set_seconds(seconds[i]);
        }
        if (key && e.key == KEY_LEFT) set_seconds(limit-1);
        if (key && e.key == KEY_RIGHT) set_seconds(limit+1);
        if (key && e.key == KEY_UP) set_seconds(limit+60);
        if (key && e.key == KEY_DOWN) set_seconds(limit-60);
    } else if (e.action == DRAW) {
        label((struct rect){x,y+127,CONTENT,60},BODY,MUTED,"Pause to change the duration");
    }
    int w = stopwatch ? 104 : 162;
    const char *action = t->running ? "Pause" : done ? "Restart" : elapsed ? "Resume" : "Start";
    if (press(e,(struct rect){x,y+225,w,38},action,true) ||
        (key && (e.key == KEY_SPACE || e.key == KEY_ENTER || e.key == KEY_NUM_ENTER))) {
        timer_toggle(t,now);
        if (!stopwatch) rearm_clock();
        klog("DEBUG","%s %s at %lu ticks",stopwatch ? "stopwatch" : "timer",
             t->running ? "started" : "paused",timer_elapsed(t,now));
    }
    if (press(e,(struct rect){x+CONTENT-w,y+225,w,38},"Reset",false) || (key && e.key == KEY_R)) {
        timer_reset(t,t->limit);
        if (stopwatch) split_count = 0;
        else rearm_clock();
    }
}

bool alarm_pending(void) { return ringing; }

static void alarm_view(struct ui_event e) {
    int x = e.area.x+PAD, y = e.area.y+128;
    bool key = e.action == KEY;
    int next = (sample.hour*60 + sample.minute + 1) % 1440;
    if (alarm_minute < 0 && available) alarm_minute = next;
    bool editing = !alarm.armed && !ringing;
    if (editing && !available) {
        if (e.action == DRAW)
            label((struct rect){x,y,CONTENT,250},BODY,MUTED,"Waiting for a valid clock");
        return;
    }
    if (editing) {
        const char *steps[] = {"-1 h","+1 h","-1 min","+1 min"};
        const int deltas[] = {-60,60,-1,1};
        const enum key_code keys[] = {KEY_DOWN,KEY_UP,KEY_LEFT,KEY_RIGHT};
        for (int i = 0; i < 4; ++i) {
            if (press(e,(struct rect){x+86*i,y+121,78,34},steps[i],false) ||
                (key && e.key == keys[i]))
                alarm_minute = (alarm_minute+1440+deltas[i]) % 1440;
        }
        if (press(e,(struct rect){x,y+166,CONTENT,34},"Next minute",false) ||
            (key && e.key == KEY_HOME))
            alarm_minute = next;
    }
    struct wall_alarm preview = alarm;
    bool valid = !editing || alarm_set(&preview,&sample,alarm_minute);
    if (e.action == DRAW) {
        const char *state = ringing ? "Alarm reached" : !available ? "Waiting for clock" :
                            editing ? "One-time alarm" : "Alarm set";
        label((struct rect){x,y+5,CONTENT,30},BODY,ringing ? accent : MUTED,state);
        char stamp[24], date[48];
        struct rtc_time time = sample;
        time.hour = alarm_minute/60;
        time.minute = alarm_minute%60;
        format_time(stamp,sizeof stamp,editing ? &time : &alarm.target,clock_24,false);
        label((struct rect){x,y+38,CONTENT,37},LARGE,INK,stamp);
        struct rtc_time t = preview.target;
        if (valid) format(date,sizeof date,"%u %s %u",t.day,month_name(t.month),t.year);
        label((struct rect){x,y+78,CONTENT,24},SMALL,MUTED,valid ? date : "Date out of range");
        if (!editing) {
            line(x,y+118,x+CONTENT,y+118,BORDER);
            label((struct rect){x,y+132,CONTENT,60},BODY,INK,
                  ringing ? "Dismiss to set another alarm" : "Active while this session runs");
        }
    }
    const char *action = ringing ? "Dismiss" : alarm.armed ? "Cancel alarm" : "Set alarm";
    struct rect submit = {x,y+225,CONTENT,38};
    if (!valid) {
        if (e.action == DRAW) label(submit,BODY,DIM,action);
        return;
    }
    if (press(e,submit,action,true) ||
        (key && !e.repeat && (e.key == KEY_SPACE || e.key == KEY_ENTER || e.key == KEY_NUM_ENTER))) {
        if (editing) {
            alarm = preview;
            klog("DEBUG","wall alarm armed");
        } else {
            klog("DEBUG",ringing ? "wall alarm dismissed" : "wall alarm canceled");
            ringing = alarm.armed = false;
            alarm_minute = -1;
        }
    }
}

void clock_panel(struct ui_event e) {
    static const char *tabs[] = {"Calendar","Stopwatch","Timer","Alarm"};
    struct rect b = e.area = clock_area();
    if (e.action == DRAW) {
        round_box((struct rect){b.x-1,b.y-1,b.w+2,b.h+2},13,BORDER);
        round_box(b,12,BG);
        header(b);
        line(b.x+PAD,b.y+114,b.x+b.w-PAD,b.y+114,BORDER);
    } else if (e.action == KEY) {
        if (e.key == KEY_ESC) { toggle_clock(); return; }
        if (e.key == KEY_TAB) {
            view = (view + (e.mods & MOD_SHIFT ? VIEWS-1 : 1)) % VIEWS;
            return;
        }
    }
    for (unsigned i = 0; i < VIEWS; i++) {
        int w = CONTENT/VIEWS;
        struct rect r = {b.x+PAD+(int)i*w,b.y+76,w,38};
        if (e.action == CLICK && inside(r,e.x,e.y)) { view = i; return; }
        if (e.action != DRAW) continue;
        if (hovered(r)) round_box(r,5,PANEL);
        label(r,BODY,view == i ? accent : MUTED,tabs[i]);
        if (view == i) fill((struct rect){r.x+8,r.y+r.h-2,r.w-16,3},accent);
    }
    if (view == CALENDAR) calendar(e);
    else if (view == ALARM) alarm_view(e);
    else timer_view(e);
}
