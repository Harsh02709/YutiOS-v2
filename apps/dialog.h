#ifndef YUTI_APP_DIALOG_H
#define YUTI_APP_DIALOG_H

#include <string.h>
#include <yuti/fs.h>
#include <yuti/graphics.h>
#include <yuti/log.h>

/* Single-line input or confirmation, shared by Files and Notes. */
struct dialog {
    char value[FS_PATH_MAX + 1];
    int caret;
    bool selected;
    const char *error;
};

/* WAIT lets the desktop process other events while the draft stays open. */
enum decision { WAIT, ACCEPT, CANCEL };

static void dialog_start(struct dialog *d, const char *initial)
{
    d->caret = (int)format(d->value, sizeof d->value, "%s", initial);
    if (d->caret > FS_PATH_MAX)
        d->caret = FS_PATH_MAX;
    d->selected = d->caret != 0;
    d->error = NULL;
}

static void dialog_key(struct dialog *d, struct ui_event e)
{
    int n = (int)strlen(d->value);
    if (e.key == KEY_A && (e.mods & MOD_CTRL)) {
        d->selected = true;
        d->caret = n;
        return;
    }
    bool insert = e.ascii >= ' ' && e.ascii <= '~' && !(e.mods & (MOD_CTRL | MOD_ALT));
    bool erase = e.key == KEY_BACKSPACE || e.key == KEY_DELETE;
    if (d->selected && (insert || erase)) {
        d->caret = n = 0;
        d->value[0] = '\0';
    }
    if (insert && n >= FS_PATH_MAX) {
        d->error = "Input too long";
        return;
    }
    if (e.key == KEY_HOME || (d->selected && e.key == KEY_LEFT))
        d->caret = 0;
    else if (e.key == KEY_END)
        d->caret = n;
    else if (e.key == KEY_LEFT && d->caret)
        --d->caret;
    else if (e.key == KEY_RIGHT && d->caret < n)
        ++d->caret;
    else if (insert) {
        char *p = d->value + d->caret;
        memmove(p + 1, p, n - d->caret + 1);
        *p = e.ascii;
        ++d->caret;
    } else if ((e.key == KEY_BACKSPACE && d->caret) ||
               (e.key == KEY_DELETE && d->caret < n)) {
        if (e.key == KEY_BACKSPACE)
            --d->caret;
        char *p = d->value + d->caret;
        memmove(p, p + 1, n - d->caret);
    } else if (!erase && e.key != KEY_LEFT && e.key != KEY_RIGHT) {
        return;
    }
    d->selected = false;
    d->error = NULL;
}

static enum decision dialog_event(struct dialog *d, struct ui_event e, bool editing,
                                  const char *title, const char *detail, const char *action)
{
    int x = e.area.x + (e.area.w - 458) / 2;
    int y = e.area.y + (e.area.h - 174) / 2;
    struct rect box = {x + 18, y + 45, 422, 34};
    struct rect ok = {x + 339, y + 122, 101, 33};
    struct rect cancel = {x + 244, y + 122, 86, 33};
    int first = d->caret > 44 ? d->caret - 44 : 0;
    if (e.action == DRAW) {
        shade(e.area, 0, 98);
        round_box((struct rect){x - 1, y - 1, 460, 176}, 11, BORDER);
        round_box((struct rect){x, y, 458, 174}, 10, PANEL);
        text(x + 18, y + 16, BOLD, INK, title);
        round_box(box, 5, BG);
        struct rect old = clip_to((struct rect){box.x + 9, box.y, box.w - 18, box.h});
        int caret = box.x + 9 + (d->caret - first) * 9;
        if (editing && d->selected)
            fill((struct rect){box.x + 9, box.y + 6, caret - box.x - 9, 22}, BORDER);
        text(box.x + 9, box.y + 9, MONO, INK, d->value + first);
        if (editing)
            fill((struct rect){caret, box.y + 7, 2, 20}, accent);
        restore_clip(old);
        text(x + 18, y + 88, SMALL, d->error ? DANGER : MUTED, d->error ? d->error : detail);
        button(cancel, "Cancel", false);
        button(ok, action, true);
    } else if (e.action == CLICK) {
        if (inside(ok, e.x, e.y))
            return ACCEPT;
        if (inside(cancel, e.x, e.y))
            return CANCEL;
        if (editing && inside(box, e.x, e.y)) {
            int column = first + (e.x - box.x - 5) / 9;
            int n = (int)strlen(d->value);
            d->caret = column > n ? n : column;
            d->selected = false;
        }
    } else if (e.action == KEY) {
        if (e.key == KEY_ESC)
            return CANCEL;
        /* The same held key may have just opened a discard or replace prompt. */
        if (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER)
            return e.repeat ? WAIT : ACCEPT;
        if (editing)
            dialog_key(d, e);
    }
    return WAIT;
}

static enum fs_status app_path(char out[FS_PATH_MAX + 1], const char *base, const char *name)
{
    if (!*name)
        return FS_INVALID;
    if (*name == '/')
        return format(out, FS_PATH_MAX + 1, "%s", name) > FS_PATH_MAX ? FS_TOO_LONG : FS_OK;
    size_t n = format(out, FS_PATH_MAX + 1, "%s/%s", base[1] ? base : "", name);
    return n > FS_PATH_MAX ? FS_TOO_LONG : FS_OK;
}

#endif
