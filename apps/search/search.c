#include "preview.h"
#include <string.h>
#include <yuti/clipboard.h>
#include <yuti/fs.h>
#include <yuti/graphics.h>
#include <yuti/log.h>

/* Keep the editable query separate from the scope and type controls.
 * lookup() combines them into the same syntax Terminal accepts. */
static char query[96];
static char directory[FS_PATH_MAX+1];
enum { FOLDER = 3 };
static int selected;
static struct {
    uint64_t revision;
    bool in_folder, missing;
    char terms[sizeof query + sizeof "in:home type:paint "];
    struct fs_match hits[FS_MAX_ENTRIES];
    struct fs_hint hint;
    int count;
} results;
static unsigned scope, file_type;
static const char *const types[] = {"", "type:text ", "type:paint "};
static const char *const filters[] = {"", "in:home ", "in:docs ", ""};

static void reset_search(void) {
    preview_close();
    memset(&results,0,sizeof results);
    memset(query,0,sizeof query);
    directory[0] = 0;
    selected = scope = file_type = 0;
}

void search_folder(const char *path) {
    reset_search();
    if (strcmp(path,"/")) {
        strcpy(directory,path);
        scope = FOLDER;
    }
    launch(SEARCH);
}

static unsigned places(void) {
    return *directory ? 4 : 3;
}

static void scopes(struct ui_event e) {
    static const char *const names[] = {"All", "Home", "Guides", "Folder"};
    int step = *directory ? 55 : 73;
    for (unsigned i = 0; i < places(); ++i) {
        struct rect tab = {e.area.x+22+(int)i*step, e.area.y+79, step-3, 28};
        if (e.action == CLICK && inside(tab,e.x,e.y)) {
            scope = i;
            selected = 0;
        }
        if (e.action != DRAW) continue;
        if (scope == i || hovered(tab))
            round_box(tab,6,scope == i ? RAISED : PANEL);
        label(tab,SMALL,scope == i ? accent : MUTED,names[i]);
    }
    static const char *const labels[] = {"Any file", "Text", "Paint"};
    struct rect type = {e.area.x+244,e.area.y+79,82,28};
    if ((e.action == CLICK && inside(type,e.x,e.y)) ||
        (e.action == KEY && e.key == KEY_F3)) {
        file_type = (file_type + ((e.mods & MOD_SHIFT) ? 2 : 1)) % 3;
        selected = 0;
    }
    if (e.action == DRAW) button(type,labels[file_type],file_type != 0);
}

static void snippet(struct rect r, struct fs_match hit) {
    char s[120];
    /* Leave room for the match even when preceding glyphs are wide. */
    size_t context = r.w < 400 ? 14 : 24;
    size_t start = hit.length && hit.offset > context ? hit.offset-context : 0;
    if (start) {
        while (start < hit.offset && hit.file->text[start-1] > ' ') ++start;
        while (start < hit.offset && hit.file->text[start] <= ' ') ++start;
        text(r.x,r.y,SMALL,MUTED,"... ");
        int skip = measure(SMALL,"... ");
        r.x += skip;
        r.w -= skip;
    }
    size_t n = hit.file->size-start;
    if (n >= sizeof s) n = sizeof s - 1;
    for (size_t i=0; i<n; i++) {
        char c = hit.file->text[start+i];
        s[i] = c < ' ' ? ' ' : c;
    }
    s[n] = 0;
    int width = measure(SMALL,s);
    bool clipped = start+n < hit.file->size || width > r.w;
    if (clipped) {
        int limit = r.w - measure(SMALL,"...");
        while (n && width > limit) {
            width -= measure(SMALL,s+n-1);
            s[--n] = 0;
        }
        text(r.x+width,r.y,SMALL,MUTED,"...");
    }
    struct rect old = clip_to(r);
    text(r.x,r.y,SMALL,MUTED,s);
    if (hit.length && hit.offset-start < n) {
        size_t a = hit.offset-start;
        char first = s[a];
        s[a] = 0;
        int x = r.x + measure(SMALL,s);
        s[a] = first;
        if (a + hit.length < n) s[a+hit.length] = 0;
        text(x,r.y,SMALL,accent,s+a);
    }
    restore_clip(old);
}

/* A list, preview and pointer motion can all redraw the same query.
 * Recheck the generation before using any borrowed result. */
static void lookup(void) {
    char terms[sizeof results.terms];
    format(terms,sizeof terms,"%s%s%s",filters[scope],types[file_type],query);
    uint64_t revision = fs_index_revision();
    bool local = scope == FOLDER;
    /* Opening a different folder clears the cache even for identical terms. */
    if (revision == results.revision && local == results.in_folder &&
        !strcmp(terms,results.terms)) return;
    results.revision = revision;
    results.in_folder = local;
    strcpy(results.terms,terms);
    results.count = (int)fs_search_in(local ? directory : "/",terms,results.hits,
                                      FS_MAX_ENTRIES,&results.hint);
    const struct fs_entry *entry;
    results.missing = local && !results.count &&
                     (fs_open(directory,&entry) != FS_OK || !entry->directory);
}

static bool offer(struct ui_event e) {
    const struct fs_hint *hint = &results.hint;
    size_t n = strlen(query), length = strlen(hint->word);
    if (!length || hint->length > n || n-hint->length+length >= sizeof query) return false;
    /* Generated filter tokens precede the editable part of the query. */
    size_t prefix = strlen(results.terms)-n;
    if (hint->offset < prefix || hint->offset+hint->length > prefix+n) return false;
    struct rect b = e.area;
    char choice[48];
    format(choice,sizeof choice,"Try %s",hint->word);
    int w = measure(BODY,choice)+44;
    if (w < 150) w = 150;
    struct rect box = {b.x+(b.w-w)/2,b.y+b.h/2+40,w,36};
    if (e.action == DRAW) {
        button(box,choice,true);
    } else if ((e.action == CLICK && inside(box,e.x,e.y)) ||
               (e.action == KEY && (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER))) {
        size_t i = hint->offset-prefix;
        memmove(query+i+length,query+i+hint->length,n-i-hint->length+1);
        memcpy(query+i,hint->word,length);
        selected = 0;
    }
    return true;
}

bool search_ui(struct ui_event e) {
    struct rect b = e.area;
    struct rect field = {b.x+22,b.y+19,b.w-44,52};
    struct rect clear = {field.x+field.w-69,field.y+9,59,34};
    if (e.action == KEY && e.repeat && (e.key == KEY_ESC || e.key == KEY_F2 ||
        e.key == KEY_ENTER || e.key == KEY_NUM_ENTER || e.key == KEY_F3)) return true;
    if (e.action == CLOSE || (!preview_active() && e.action == CLICK && inside(clear,e.x,e.y))) {
        reset_search();
        return true;
    }
    if (!preview_active() && e.action == KEY) {
        size_t n = strlen(query);
        if (e.key == KEY_TAB) {
            scope = (scope + ((e.mods & MOD_SHIFT) ? places()-1 : 1)) % places();
            selected = 0;
        } else if (e.key == KEY_V && (e.mods & MOD_CTRL)) {
            const char *error = clipboard_paste_line(query, sizeof query, n);
            if (error) {
                notify(error);
                return true;
            }
            selected = 0;
        } else if (e.key == KEY_ESC || (e.key == KEY_L && (e.mods & MOD_CTRL))) {
            if (!n && !scope && !file_type && e.key == KEY_ESC) close_app(SEARCH);
            reset_search();
        } else if (e.key == KEY_BACKSPACE && n) query[--n] = 0;
        else if (e.ascii >= ' ' && e.ascii <= '~' && n+1 < sizeof query) {
            query[n] = e.ascii;
            query[n+1] = 0;
        } else if (e.key == KEY_DOWN) selected++;
        else if (e.key == KEY_UP) selected--;
        if (e.key == KEY_BACKSPACE || e.ascii >= ' ') selected = 0;
    }
    if (!preview_active()) scopes(e);
    lookup();
    struct fs_match *hits = results.hits;
    const char *terms = results.terms;
    int count = results.count;
    if (preview_active() && preview_event(e,hits,count,&selected)) return true;
    if (e.action == SCROLL) selected -= e.wheel;
    if (selected >= count) selected = count - 1;
    if (selected < 0) selected = 0;
    if (e.action == KEY && e.key == KEY_F2 && count) {
        preview_begin(hits+selected);
        return true;
    }
    if (e.action == KEY && (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER) && count) {
        open_document(hits[selected].file->path);
        return true;
    }
    bool suggested = !count && offer(e);
    bool active = *terms || scope == FOLDER;
    int inset = scope == FOLDER ? 28 : 0;
    if (e.action == DRAW) {
        round_box(field,10,RAISED);
        icon(SEARCH,field.x+12,field.y+10,accent);
        int x = field.x+55;
        const char *visible = query;
        while (measure(BODY,visible) > field.w-140) ++visible;
        text(x,field.y+18,BODY,*query ? INK : MUTED,*query ? visible : "Search documents and guides");
        int caret = *query ? x+measure(BODY,visible)+2 : x-4;
        fill((struct rect){caret,field.y+17,2,18},accent);
        if (active || *directory) button(clear,"Clear",false);
        char status[60];
        format(status,sizeof status,"%d result%s",count,count == 1 ? "" : "s");
        if (active) text(b.x+b.w-109-measure(SMALL,status),b.y+86,SMALL,MUTED,status);
        circle(b.x+b.w-82,b.y+93,3,accent);
        text(b.x+b.w-72,b.y+86,SMALL,MUTED,"Offline");
        if (scope == FOLDER) {
            const char *tail = directory;
            while (*tail && measure(SMALL,tail) > b.w-148) ++tail;
            text(b.x+26,b.y+117,SMALL,MUTED,"Searching");
            int left = b.x+104;
            if (tail != directory) {
                text(left,b.y+117,SMALL,accent,"...");
                left += measure(SMALL,"...");
            }
            text(left,b.y+117,SMALL,accent,tail);
        }
        if (!count) {
            label((struct rect){b.x,b.y+b.h/2-6,b.w,40}, LARGE, INK,
                  results.missing ? "Folder moved or removed" :
                  active ? "No matches" : "Find a note, file or topic");
            if (!active) {
                const char *hint = "Search for an exact phrase with quotes";
                label((struct rect){b.x,b.y+b.h/2+30,b.w,26},BODY,MUTED,hint);
                label((struct rect){b.x,b.y+b.h/2+56,b.w,26},BODY,accent,"\"keyboard interrupts\"");
            } else if (!suggested) {
                label((struct rect){b.x,b.y+b.h/2+38,b.w,30},BODY,MUTED,
                      results.missing ? "Select All to search everywhere." :
                                        "Try a shorter word or change the filter.");
            }
        }
        line(b.x+22,b.y+b.h-36,b.x+b.w-23,b.y+b.h-36,BORDER);
        const char *keys = count ?
            "Tab   Place     F3   Type     F2   Preview     Enter   Open     Esc   Clear" :
            suggested ? "Tab   Place     F3   Type     Enter   Try suggestion     Esc   Clear" :
            active ? "Tab   Place     F3   Type     Esc   Clear" :
                     "Tab   Place     F3   Type     Esc   Close";
        text(b.x+24,b.y+b.h-25,SMALL,MUTED,keys);
    }
    int rows = (b.h-153-inset)/62;
    int first = selected >= rows ? selected-rows+1 : 0;
    if (e.action == DRAW && count > rows) {
        int track = rows*62-3, thumb = track*rows/count;
        if (thumb < 12) thumb = 12;
        int pos = (track-thumb)*first/(count-rows);
        round_box((struct rect){b.x+b.w-11,b.y+117+inset+pos,4,thumb},2,DIM);
    }
    for (int i = first; i < count && i < first+rows; ++i) {
        struct rect r = {b.x+18,b.y+117+inset+(i-first)*62,b.w-36,59};
        struct rect peek = {r.x+r.w-99,r.y+13,88,33};
        if (e.action == CLICK && inside(r,e.x,e.y)) {
            selected = i;
            if (inside(peek,e.x,e.y)) preview_begin(hits+i);
            else open_document(hits[i].file->path);
            break;
        }
        if (e.action != DRAW) continue;
        if (i == selected || hovered(r)) {
            round_box(r,7,i == selected ? RAISED : PANEL);
            if (i == selected) round_box((struct rect){r.x,r.y+12,3,35},1,accent);
            button(peek,"Preview",false);
        }
        r.w -= 100;
        bool drawing = hits[i].file->drawing;
        icon(drawing ? PAINT : NOTES,r.x+10,r.y+13,i == selected ? accent : MUTED);
        struct rect old = clip_to((struct rect){r.x+52,r.y,r.w-64,r.h});
        const char *path = hits[i].file->path;
        int left = r.x+52;
        if (measure(BOLD,path) > r.w-64) {
            text(left,r.y+9,BOLD,MUTED,"...");
            left += measure(BOLD,"...");
            while (*path && measure(BOLD,path) > r.x+r.w-12-left)
                ++path;
        }
        text(left,r.y+9,BOLD,INK,path);
        if (drawing) text(r.x+52,r.y+33,SMALL,MUTED,"Paint drawing    80 x 48    XPM2");
        else snippet((struct rect){r.x+52,r.y+33,r.w-64,20},hits[i]);
        restore_clip(old);
    }
    return true;
}
