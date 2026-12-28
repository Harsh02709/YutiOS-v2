#ifndef YUTI_SHELL_H
#define YUTI_SHELL_H
#include <yuti/graphics.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
enum { BAR = 36, DOCK = 80, TITLE = 38 };
struct application {
    const char *name;
    bool (*event)(struct ui_event);
    int w, h, min_w, min_h;
};
/* A snapped window can also be maximized. Restoring from maximized
 * uses saved, then unsnapping uses floating to recover the free frame. */
struct window {
    struct rect frame, saved, floating;
    int snapped;
    bool open, minimized, maximized;
};
extern const struct application apps[APP_COUNT];
extern struct window windows[APP_COUNT];
extern int pointer_x, pointer_y, sensitivity;
extern bool pointer_down, menu_open, clock_24, big_pointer;
enum app focused(void);
void open_tasks(void);
void restore_preferences(bool startup);
void tasks_view(struct ui_event e);
extern bool clock_open;
struct rect clock_area(void);
void toggle_clock(void);
void clock_panel(struct ui_event e);
void clock_start(void);
bool clock_read(struct rtc_time *date);
bool clock_expired(void);
bool alarm_pending(void);
bool clock_animating(void);
void compose(const enum app *order, int count, struct rect dirty);
void draw_window(enum app app, struct rect dirty);
extern bool dock_motion;
bool animate_dock(uint64_t tick);
void panels(void);
bool panel_click(void);
void cursor(void);
bool expire_notification(uint64_t now);
YUTI_END_DECLS

#endif
