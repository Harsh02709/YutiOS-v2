#include <yuti/clip.hpp>
#include "preview.h"

#include <string.h>
#include <yuti/graphics.h>
#include <yuti/log.h>
#include <yuti/xpm.h>

static char path[FS_PATH_MAX+1];
static int first;

void preview_begin(const fs_match *hit) {
    strcpy(path,hit->file->path);
    first = -1;
}

void preview_close() { *path = 0; }
bool preview_active() { return *path != 0; }

enum { ADVANCE = 9, LEADING = 20 };
/* A byte per line is possible. Keep the bounded offset table off the
 * kernel stack and recompute after edits or window size changes. */
static_assert(FS_TEXT_MAX <= UINT16_MAX, "line offsets");
static uint16_t starts[FS_TEXT_MAX+1];

static int wrap(const char *s, int columns) {
    int n = 0, at = 0;
    for (;;) {
        int start = at, space = -1;
        starts[n++] = at;
        while (s[at] && s[at] != '\n' && at-start < columns) {
            if (s[at] == ' ') space = at;
            ++at;
        }
        if (!s[at]) return n;
        if (s[at] == '\n') ++at;
        else if (space > start) at = space+1;
    }
}

static void document(ui_event e, rect pane, const fs_match *hit) {
    const fs_entry *file = hit->file;
    int cols = (pane.w-40)/ADVANCE, rows = (pane.h-24)/LEADING;
    if (cols < 1 || rows < 1) return;
    if (cols > 255) cols = 255;
    int total = wrap(file->text,cols);
    int limit = total > rows ? total-rows : 0;
    /* Jump to the match once. Repeating this would undo manual scrolling. */
    if (first < 0) {
        first = 0;
        while (hit->length && first+1 < total && starts[first+1] <= hit->offset)
            ++first;
        first -= rows/3;
    }
    if (e.action == SCROLL) first -= 3*e.wheel;
    if (e.action == KEY) {
        switch (e.key) {
        case KEY_UP: --first; break;
        case KEY_DOWN: ++first; break;
        case KEY_PAGE_UP: first -= rows; break;
        case KEY_PAGE_DOWN: first += rows; break;
        case KEY_HOME: first = 0; break;
        case KEY_END: first = limit; break;
        default: break;
        }
    }
    if (first < 0) first = 0;
    if (first > limit) first = limit;
    if (e.action != DRAW) return;

    int bottom = first+rows < total ? first+rows : total;
    {
        const ScopedClip clip_scope(pane);
        for (int i = first; i < bottom; ++i) {
            size_t start = starts[i], end = i+1 < total ? starts[i+1] : file->size;
            if (end > start && file->text[end-1] == '\n') --end;
            char line[256];
            for (size_t j = start; j < end; ++j)
                line[j-start] = file->text[j] < ' ' ? ' ' : file->text[j];
            line[end-start] = 0;
            int x = pane.x+16, y = pane.y+14+(i-first)*LEADING;
            size_t a = hit->offset > start ? hit->offset : start;
            size_t b = hit->offset + hit->length;
            if (b > end) b = end;
            if (a < b) {
                round_box(rect{x+(int)(a-start)*ADVANCE-1,y-2,
                                        (int)(b-a)*ADVANCE+2,19},3,accent);
                char saved = line[a-start];
                line[a-start] = 0;
                text(x,y,MONO,INK,line);
                line[a-start] = saved;
                text(x+(int)(b-start)*ADVANCE,y,MONO,INK,line+(b-start));
                line[b-start] = 0;
                text(x+(int)(a-start)*ADVANCE,y,MONO,BG,line+(a-start));
            } else text(x,y,MONO,INK,line);
        }
        if (!file->size) label(pane,BODY,MUTED,"Empty document");
        if (limit) {
            int track = pane.h-20, thumb = track*rows/total;
            if (thumb < 12) thumb = 12;
            int pos = (track-thumb)*first/limit;
            round_box(rect{pane.x+pane.w-9,pane.y+10+pos,4,thumb},2,DIM);
        }
    }
    char status[64];
    format(status,sizeof status,"%d-%d of %d lines",first+1,bottom,total);
    text(pane.x,pane.y+pane.h+14,SMALL,MUTED,status);
    if (limit) text(pane.x+pane.w-142,pane.y+pane.h+14,SMALL,MUTED,"PgUp / PgDn   Scroll");
}

bool preview_event(ui_event e, const fs_match *hits, int count, int *selected) {
    rect b = e.area;
    rect back = {b.x+20,b.y+14,76,32};
    rect open = {b.x+b.w-96,b.y+14,76,32};
    int i = 0;
    while (i < count && strcmp(hits[i].file->path,path)) ++i;
    if (i < count) *selected = i;
    if ((e.action == KEY && (e.key == KEY_ESC || e.key == KEY_F2)) ||
        (e.action == CLICK && inside(back,e.x,e.y))) {
        preview_close();
        return true;
    }
    if (i == count) {
        /* Keep Back available, but never open a different result in
         * response to an Enter meant for a missing file. */
        if (e.action == DRAW) {
            button(back,"Back",false);
            label(b,BODY,MUTED,"This file is no longer in the results");
        }
        return true;
    }
    if ((e.action == KEY && (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER)) ||
        (e.action == CLICK && inside(open,e.x,e.y))) {
        preview_close();
        open_document(hits[i].file->path);
        return true;
    }
    rect pane = {b.x+20,b.y+61,b.w-40,b.h-111};
    if (e.action == DRAW) {
        button(back,"Back",false);
        button(open,"Open",true);
        rect title = {b.x+106,b.y+14,b.w-212,32};
        const char *tail = path;
        while (*tail && measure(BOLD,tail) > title.w-24) ++tail;
        char name[FS_PATH_MAX+4];
        format(name,sizeof name,"%s%s",tail == path ? "" : "...",tail);
        label(title,BOLD,INK,name);
        round_box(pane,8,PANEL);
    }
    if (!hits[i].file->drawing) {
        document(e,pane,hits+i);
    } else if (e.action == DRAW) {
        static xpm_image image;
        if (xpm_decode(hits[i].file,&image)) {
            rect inset = {pane.x+14,pane.y+14,pane.w-28,pane.h-28};
            image_draw(image_fit(inset,1),&image);
            text(pane.x,pane.y+pane.h+14,SMALL,MUTED,"Paint drawing    80 x 48    XPM2");
        } else label(pane,BODY,MUTED,"Unable to preview drawing");
    }
    return true;
}
