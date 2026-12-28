#include "apps/dialog.h"
#include <yuti/clipboard.h>
#include <yuti/home.h>
#include <yuti/user.h>

#define CELL 9
#define LEADING 21
#define REVISIONS 16

struct revision {
    char value[FS_TEXT_MAX + 1];
    int anchor, caret;
};

/* A bounded ring stores document and selection together. Undoing never
 * rewinds the saved copy used to detect external edits. */
static struct revision revisions[REVISIONS];
static struct revision *doc = revisions;
static int current, undo_count, redo_count;
static char saved[FS_TEXT_MAX + 1];
static char path[FS_PATH_MAX + 1], query[FS_PATH_MAX + 1];
static bool dragging, reveal, at_wrap;
static int first;
static enum { EDIT, SAVE_AS, OVERWRITE, DISCARD, DISCARD_NEW, CLOSE_NOTE, FIND, MATCH, SUBSTITUTE, STATS } mode;
static struct dialog dialog;
static char needle[FS_PATH_MAX + 1], replace_hint[80];

static bool dirty(void)
{
    return strcmp(saved, doc->value) != 0;
}

static int clamp(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static int start(void)
{
    return doc->anchor < doc->caret ? doc->anchor : doc->caret;
}

static int end(void)
{
    return doc->anchor > doc->caret ? doc->anchor : doc->caret;
}

static void seek(int position, bool extend)
{
    at_wrap = false;
    doc->caret = clamp(position, 0, (int)strlen(doc->value));
    if (!extend)
        doc->anchor = doc->caret;
    reveal = true;
}

static void step_revision(int delta)
{
    if ((delta < 0 && !undo_count) || (delta > 0 && !redo_count))
        return;
    current = (current + delta + REVISIONS) % REVISIONS;
    doc = &revisions[current];
    undo_count += delta;
    redo_count -= delta;
    at_wrap = false;
    reveal = true;
}

/* Replace the half-open range [from, to). An empty range inserts text,
 * an empty string deletes it, and either operation costs one undo slot. */
static void replace(int from, int to, const char *insert)
{
    int n = (int)strlen(insert);
    int tail = (int)strlen(doc->value) - to;
    if (from + n + tail > FS_TEXT_MAX) {
        notify("Note full. Save a new file to continue");
        return;
    }
    if (from == to && !n)
        return;
    current = (current + 1) % REVISIONS;
    struct revision *next = &revisions[current];
    memcpy(next->value, doc->value, from);
    memcpy(next->value + from, insert, n);
    memcpy(next->value + from + n, doc->value + to, tail + 1);
    doc = next;
    if (undo_count < REVISIONS - 1)
        ++undo_count;
    redo_count = 0;
    seek(from + n, false);
}

static bool load_clean(const char *name)
{
    const struct fs_entry *file = NULL;
    if (name) {
        enum fs_status status = fs_open(name, &file);
        if (status != FS_OK || file->directory) {
            notify(fs_error(status == FS_OK ? FS_IS_DIR : status));
            return false;
        }
    }
    current = undo_count = redo_count = first = 0;
    doc = revisions;
    strcpy(path, file ? file->path : "");
    strcpy(saved, file ? file->text : "");
    strcpy(doc->value, saved);
    doc->anchor = doc->caret = 0;
    dragging = at_wrap = false;
    query[0] = '\0';
    mode = EDIT;
    return true;
}

bool notes_load(const char *name)
{
    if (name && strlen(name) > FS_PATH_MAX) {
        notify(fs_error(FS_TOO_LONG));
        return false;
    }
    if (dirty()) {
        mode = name ? DISCARD : DISCARD_NEW;
        dialog_start(&dialog, name ? name : (*path ? path : "Untitled"));
        return false;
    }
    return load_clean(name);
}

static void save_as(void)
{
    mode = SAVE_AS;
    dialog_start(&dialog, *path ? path : "");
}

static void save(const char *name, bool confirmed)
{
    /* File entries are borrowed. Bind each prompt to the exact contents
     * at the time it opened, even if another app writes while it is up. */
    static char overwrite_text[FS_TEXT_MAX + 1];
    const struct fs_entry *file;
    enum fs_status status = fs_open(name, &file);
    if (status == FS_OK && file->directory)
        status = FS_IS_DIR;
    if (status == FS_OK && file->read_only)
        status = FS_READ_ONLY;
    if (confirmed && status == FS_NOT_FOUND) {
        mode = SAVE_AS;
        dialog.error = "File moved or removed. Save to create it again.";
        return;
    }
    if (status == FS_OK && ((!confirmed && strcmp(file->path, path)) ||
                            strcmp(file->text, confirmed ? overwrite_text : saved))) {
        strcpy(overwrite_text, file->text);
        mode = OVERWRITE;
        dialog_start(&dialog, file->path);
        if (confirmed)
            dialog.error = "File changed again. Replace this version?";
        return;
    }
    if (status == FS_OK || status == FS_NOT_FOUND)
        status = fs_write(name, doc->value);
    if (status != FS_OK) {
        if (mode != SAVE_AS)
            save_as();
        dialog.error = fs_error(status);
        return;
    }
    fs_open(name, &file);
    strcpy(path, file->path);
    strcpy(saved, doc->value);
    mode = EDIT;
    if (home_writable() && fs_in_home(path))
        notify(fs_home_dirty() ? "Saved in RAM. Open Storage to take a snapshot." :
                                 "Already saved on disk");
    else
        notify("Saved in RAM until reboot");
}

static void find_next(void)
{
    if (!*query) {
        mode = FIND;
        dialog_start(&dialog, "");
        return;
    }
    const char *hit = strstr(doc->value + end(), query);
    if (!hit)
        hit = strstr(doc->value, query);
    if (!hit) {
        notify("No match in this note");
        return;
    }
    doc->anchor = (int)(hit - doc->value);
    seek(doc->anchor + (int)strlen(query), true);
}

/* Count original, non-overlapping matches before reserving any undo slot.
 * The editor cannot change while the two-stage dialog is active. */
static void choose_replacement(void)
{
    if (!*dialog.value) {
        dialog.error = "Enter the text to find";
        return;
    }
    strcpy(needle, dialog.value);
    size_t size = strlen(needle), count = 0;
    for (const char *s = doc->value; (s = strstr(s, needle)); s += size)
        ++count;
    if (!count) {
        dialog.error = "No match in this note";
        return;
    }
    format(replace_hint, sizeof replace_hint, "%zu match%s. Leave blank to delete. Ctrl+Z undoes all.",
           count, count == 1 ? "" : "es");
    mode = SUBSTITUTE;
    dialog_start(&dialog, "");
}

static void replace_all(void)
{
    static char result[FS_TEXT_MAX + 1];
    const char *s = doc->value, *hit;
    size_t from = strlen(needle), to = strlen(dialog.value);
    size_t used = 0, caret = 0;
    /* Keep the candidate separate from both the live note and redo slots.
     * Never search replacement text, even if it contains the original. */
    for (;;) {
        hit = strstr(s, needle);
        size_t n = hit ? (size_t)(hit - s) : strlen(s);
        if (used + n + (hit ? to : 0) > FS_TEXT_MAX) {
            dialog.error = "Note too long. Shorten the replacement or cancel.";
            return;
        }
        memcpy(result + used, s, n);
        used += n;
        if (!hit)
            break;
        memcpy(result + used, dialog.value, to);
        used += to;
        caret = used;
        s = hit + from;
    }
    result[used] = 0;
    mode = EDIT;
    if (strcmp(result, doc->value)) {
        replace(0, (int)strlen(doc->value), result);
        seek((int)caret, false);
    }
}

/* Launch once on explicit input. Never start a program from DRAW.
 * Copy each bounded reply before launching the next job. */
static char counts[USER_OUTPUT], frequency[USER_OUTPUT];

/* Use the live buffer so Ctrl+I can count unsaved edits. A selection
 * can end mid-string, so the byte count matters as much as the pointer. */
static void statistics(void)
{
    bool selection = start() != end();
    const char *text = doc->value + (selection ? start() : 0);
    size_t length = selection ? (size_t)(end() - start()) : strlen(text);
    format(counts, sizeof counts, "%s", user_wc(text, length));
    format(frequency, sizeof frequency, "%s", user_letters(text, length));
    mode = STATS;
}

static void show_statistics(struct ui_event e)
{
    int x = e.area.x + (e.area.w - 438) / 2;
    int y = e.area.y + (e.area.h - 242) / 2;
    struct rect done = {x + 329, y + 193, 89, 32};
    if ((e.action == CLICK && inside(done, e.x, e.y)) ||
        (e.action == KEY && !e.repeat &&
         (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER || e.key == KEY_ESC)))
        mode = EDIT;
    if (e.action != DRAW)
        return;
    shade(e.area, 0, 98);
    round_box((struct rect){x-1, y-1, 440, 244}, 11, BORDER);
    round_box((struct rect){x, y, 438, 242}, 10, PANEL);
    text(x+20, y+16, BOLD, INK, start() == end() ? "Document statistics" : "Selection statistics");
    text(x+374, y+17, SMALL, DIM, "Ctrl+I");
    round_box((struct rect){x+20, y+46, 398, 131}, 7, BG);
    text(x+34, y+59, SMALL, accent, "Text");
    text(x+34, y+81, BODY, INK, counts);
    line(x+34, y+110, x+402, y+110, PANEL);
    text(x+34, y+122, SMALL, accent, "Letters   /   A to Z, ignoring case");
    text(x+34, y+144, BODY, INK, frequency);
    text(x+20, y+202, SMALL, MUTED, "Lines count newline characters.");
    button(done, "Done", true);
}

static void modal(struct ui_event e)
{
    if (mode == STATS) {
        show_statistics(e);
        return;
    }
    static const struct { const char *title, *hint, *action; } choices[] = {
        [SAVE_AS] = {"Save as", "Use a name in Home or an absolute path.", "Save"},
        [OVERWRITE] = {"Overwrite existing file?", "This will replace the current file contents.", "Replace"},
        [DISCARD] = {"Discard changes and open this note?", "Cancel to keep editing the current note.", "Discard"},
        [DISCARD_NEW] = {"Discard changes and start fresh?", "Cancel to keep editing the current note.", "Discard"},
        [CLOSE_NOTE] = {"Close without saving?", "Discard all unsaved changes to this note.", "Discard"},
        [FIND] = {"Find text", "F3 finds the next match. Ctrl+H replaces all matches.", "Find"},
        [MATCH] = {"Replace all", "Find exact text in this note. Matching is case sensitive.", "Next"},
        [SUBSTITUTE] = {"Replace with", replace_hint, "Replace all"}
    };
    bool editing = mode == FIND || mode == SAVE_AS || mode == MATCH || mode == SUBSTITUTE;
    enum decision result = dialog_event(&dialog, e, editing,
                                        choices[mode].title, choices[mode].hint,
                                        choices[mode].action);
    if (result == WAIT)
        return;
    if (result == CANCEL) {
        mode = EDIT;
        return;
    }
    switch (mode) {
    case SAVE_AS: {
        char target[FS_PATH_MAX + 1];
        enum fs_status status = app_path(target, FS_HOME, dialog.value);
        if (status == FS_OK)
            save(target, false);
        else
            dialog.error = fs_error(status);
        break;
    }
    case OVERWRITE:
        save(dialog.value, true);
        break;
    case DISCARD:
        mode = EDIT;
        load_clean(dialog.value);
        break;
    case DISCARD_NEW:
        load_clean(NULL);
        break;
    case CLOSE_NOTE:
        load_clean(NULL);
        close_app(NOTES);
        break;
    case MATCH:
        choose_replacement();
        break;
    case SUBSTITUTE:
        replace_all();
        break;
    case FIND:
        strcpy(query, dialog.value);
        mode = EDIT;
        find_next();
        break;
    default:
        break;
    }
}

/* Layout maps visual rows back to offsets in the unmodified document.
 * Soft wraps use no extra bytes, while an explicit LF advances line number. */
struct row { int begin, end, number; };
static struct row rows[FS_TEXT_MAX + 1];
static int total, caret_row, visible;

static void layout(struct rect page)
{
    int columns = (page.w - 3) / CELL;
    if (columns < 1)
        columns = 1;
    visible = page.h / LEADING;
    if (visible < 1)
        visible = 1;
    int line_no = 1, pos = 0;
    total = 0;
    for (;;) {
        int begin = pos, last_space = begin;
        while (doc->value[pos] && doc->value[pos] != '\n' && pos - begin < columns) {
            if (doc->value[pos] == ' ')
                last_space = pos + 1;
            ++pos;
        }
        if (doc->value[pos] && doc->value[pos] != '\n' && last_space > begin)
            pos = last_space;
        if (doc->caret >= begin &&
            !(at_wrap && doc->caret == begin && total && rows[total - 1].end == begin))
            caret_row = total;
        rows[total++] = (struct row){begin, pos, line_no};
        if (!doc->value[pos])
            break;
        if (doc->value[pos] == '\n') {
            ++line_no;
            ++pos;
        }
    }
    if (reveal)
        first = clamp(first, caret_row - visible + 1, caret_row);
    first = clamp(first, 0, total > visible ? total - visible : 0);
    reveal = false;
}

/* A soft line break has one byte offset but two visual cursor positions. */
static void seek_row(int row, int col, bool extend)
{
    seek(clamp(rows[row].begin + col, rows[row].begin, rows[row].end), extend);
    at_wrap = doc->caret == rows[row].end;
}

static void shortcut(enum key_code key, bool shift)
{
    switch (key) {
    case KEY_N: notes_load(NULL); break;
    case KEY_S:
        if (shift || !*path)
            save_as();
        else
            save(path, false);
        break;
    case KEY_H:
    case KEY_F:
        mode = key == KEY_H ? MATCH : FIND;
        dialog_start(&dialog, query);
        break;
    case KEY_Z: step_revision(shift ? 1 : -1); break;
    case KEY_Y: step_revision(1); break;
    case KEY_A:
        doc->anchor = 0;
        seek((int)strlen(doc->value), true);
        break;
    case KEY_C:
    case KEY_X:
        if (end() > start()) {
            if (!clipboard_copy(doc->value + start(), end() - start())) {
                notify("Selection could not be copied");
                return;
            }
            if (key == KEY_X)
                replace(start(), end(), "");
            notify(key == KEY_X ? "Text cut" : "Text copied");
        }
        break;
    case KEY_V:
        if (*clipboard_text())
            replace(start(), end(), clipboard_text());
        else
            notify("Clipboard is empty");
        break;
    case KEY_HOME: seek(0, shift); break;
    case KEY_END: seek((int)strlen(doc->value), shift); break;
    default: break;
    }
}

static void keyboard(struct ui_event e)
{
    bool shift = (e.mods & MOD_SHIFT) != 0;
    if (e.mods & MOD_CTRL) {
        if (e.key == KEY_I && !e.repeat) statistics();
        else shortcut(e.key, shift);
        return;
    }
    int a = start(), b = end();
    int row = caret_row;
    switch (e.key) {
    case KEY_LEFT: seek(!shift && a != b ? a : doc->caret - 1, shift); return;
    case KEY_RIGHT: seek(!shift && a != b ? b : doc->caret + 1, shift); return;
    case KEY_HOME: seek(rows[row].begin, shift); return;
    case KEY_END: seek_row(row, FS_TEXT_MAX, shift); return;
    case KEY_UP: --row; break;
    case KEY_DOWN: ++row; break;
    case KEY_PAGE_UP: row -= visible; break;
    case KEY_PAGE_DOWN: row += visible; break;
    case KEY_BACKSPACE:
        replace(a == b && a > 0 ? a - 1 : a, b, "");
        return;
    case KEY_DELETE:
        replace(a, a == b && doc->value[b] ? b + 1 : b, "");
        return;
    case KEY_F3: find_next(); return;
    case KEY_TAB: replace(a, b, "    "); return;
    case KEY_ENTER:
    case KEY_NUM_ENTER: replace(a, b, "\n"); return;
    default:
        if (e.ascii >= ' ' && e.ascii <= '~' && !(e.mods & MOD_ALT))
            replace(a, b, (char[]){e.ascii, '\0'});
        return;
    }
    row = clamp(row, 0, total - 1);
    int col = doc->caret - rows[caret_row].begin;
    seek_row(row, col, shift);
}

static void toolbar(struct ui_event e)
{
    static const struct { const char *name; enum key_code key; bool shift; } buttons[] = {
        {"New", KEY_N, false}, {"Save", KEY_S, false}, {"Save as", KEY_S, true},
        {"Find", KEY_F, false}, {"Undo", KEY_Z, false}, {"Redo", KEY_Y, false}
    };
    struct rect info = {e.area.x + e.area.w - 282, e.area.y + e.area.h - 30, 69, 26};
    if (e.action == DRAW)
        button(info, "Stats", false);
    else if (e.action == CLICK && inside(info, e.x, e.y)) {
        statistics();
        return;
    }
    int x = e.area.x + 14;
    for (size_t i = 0; i < sizeof buttons / sizeof *buttons; ++i) {
        enum key_code key = buttons[i].key;
        bool enabled = (key != KEY_Y || redo_count) && (key != KEY_Z || undo_count);
        struct rect r = {x, e.area.y + 10, i == 2 ? 82 : 63, 30};
        if (e.action == DRAW) {
            if (enabled)
                button(r, buttons[i].name, i == 1 && dirty());
            else
                label(r, BODY, DIM, buttons[i].name);
        } else if (enabled && e.action == CLICK && inside(r, e.x, e.y)) {
            shortcut(key, buttons[i].shift);
            return;
        }
        x += r.w + 6;
    }
    if (e.area.w >= 610) {
        struct rect r = {x, e.area.y + 10, 82, 30};
        if (e.action == DRAW)
            button(r, "Replace", false);
        else if (e.action == CLICK && inside(r, e.x, e.y))
            shortcut(KEY_H, false);
    }
}

static void draw(struct rect a, struct rect page)
{
    int bottom = a.y + a.h;
    line(a.x, a.y + 50, a.x + a.w - 1, a.y + 50, PANEL);
    line(a.x, bottom - 34, a.x + a.w - 1, bottom - 34, PANEL);
    line(page.x - 12, page.y, page.x - 12, bottom - 45, PANEL);
    const struct fs_entry *file;
    const char *location = "RAM only";
    if (dirty())
        location = "Edited";
    else if (home_writable() && fs_in_home(path)) {
        bool current = fs_open(path, &file) == FS_OK && !file->directory &&
                       !strcmp(file->text, saved);
        location = !current ? "Changed" : fs_home_dirty() ? "In RAM" : "On disk";
    }
    text(a.x + a.w - 15 - measure(SMALL, location), a.y + 18, SMALL,
         dirty() ? accent : MUTED, location);
    char status[48];
    int line_start = rows[caret_row].begin;
    while (line_start && doc->value[line_start - 1] != '\n')
        --line_start;
    format(status, sizeof status, "Ln %d   Col %d     %zu B", rows[caret_row].number,
           doc->caret - line_start + 1, strlen(doc->value));
    text(a.x + a.w - 15 - measure(SMALL, status), bottom - 24, SMALL, MUTED, status);
    const char *filename = *path ? path : "Untitled";
    while (*filename && measure(SMALL, filename) > a.w - 326)
        ++filename;
    if (dirty())
        circle(a.x + 18, bottom - 17, 4, accent);
    text(a.x + 31, bottom - 24, SMALL, dirty() ? accent : MUTED, filename);

    if (total > visible) {
        int thumb = clamp(page.h * visible / total, 12, page.h);
        int y = page.y + (page.h - thumb) * first / (total - visible);
        round_box((struct rect){a.x + a.w - 10, y, 4, thumb}, 2, BORDER);
    }
    for (int i = first; i < total && i < first + visible; ++i) {
        struct row r = rows[i];
        int y = page.y + (i - first) * LEADING;
        if (!r.begin || doc->value[r.begin - 1] == '\n') {
            char number[16];
            format(number, sizeof number, "%d", r.number);
            text(page.x - 23 - measure(SMALL, number), y + 3, SMALL,
                 caret_row == i ? accent : DIM, number);
        }
        int left = clamp(start(), r.begin, r.end) - r.begin;
        int right = clamp(end(), r.begin, r.end) - r.begin;
        if (end() > r.end && doc->value[r.end] == '\n')
            ++right;
        if (right > left && start() <= r.end)
            fill((struct rect){page.x + left * CELL, y, (right - left) * CELL, LEADING}, BORDER);
        char run[129];
        for (int offset = r.begin; offset < r.end; offset += 128) {
            int n = clamp(r.end - offset, 0, 128);
            memcpy(run, doc->value + offset, n);
            run[n] = '\0';
            text(page.x + (offset - r.begin) * CELL, y + 3, MONO, INK, run);
        }
        if (caret_row == i)
            fill((struct rect){page.x + (doc->caret - r.begin) * CELL, y + 1, 2, 18}, accent);
    }
}

bool notes_ui(struct ui_event e)
{
    if (e.action == CLOSE) {
        if (dirty()) {
            mode = CLOSE_NOTE;
            dialog_start(&dialog, *path ? path : "Untitled");
            return false;
        }
        load_clean(NULL);
        return true;
    }
    if (mode != EDIT && e.action != DRAW) {
        modal(e);
        return true;
    }
    struct rect a = e.area;
    struct rect page = {a.x + 68, a.y + 62, a.w - 89, a.h - 107};
    layout(page);
    if (e.action == DRAW) {
        draw(a, page);
        toolbar(e);
        if (mode != EDIT)
            modal(e);
    } else if (e.action == KEY) {
        keyboard(e);
    } else if (e.action == SCROLL) {
        first -= e.wheel * 3;
    } else if (e.action == CLICK || (e.action == DRAG && dragging)) {
        if (e.action == CLICK && !inside(page, e.x, e.y)) {
            toolbar(e);
            return true;
        }
        dragging = true;
        int row = clamp(first + (e.y - page.y) / LEADING, 0, total - 1);
        int col = (e.x - page.x + CELL / 2) / CELL;
        seek_row(row, col, e.action == DRAG || (e.mods & MOD_SHIFT));
    } else if (e.action == RELEASE) {
        dragging = false;
    }
    return true;
}
