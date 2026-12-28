#include "apps/dialog.h"
#include <yuti/home.h>

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define ROW_HEIGHT 29
#define HISTORY_LIMIT 16

enum operation { BROWSE, ADDRESS, NEW_FOLDER, NEW_FILE, RENAME, REMOVE, PASTE, PROPERTIES };
enum sort_column { NAME, SIZE };
static enum sort_column column;
static bool descending;
static enum operation operation;
static struct dialog dialog;
/* Absolute paths keep the Files history independent of Terminal's cwd. */
static char history[HISTORY_LIMIT][FS_PATH_MAX + 1] = {FS_HOME};
static int current, last;
static char selection[FS_PATH_MAX + 1];
static char clipboard[FS_PATH_MAX + 1];
static bool cut, reveal;
static int first;

static const char *folder(void)
{
    return history[current];
}

static void select_file(const char *path)
{
    format(selection, sizeof selection, "%s", path);
    reveal = *path != 0;
}

static void visit(const struct fs_entry *dir)
{
    if (strcmp(folder(), dir->path) == 0)
        return;
    if (current == HISTORY_LIMIT - 1)
        memmove(history, history + 1, sizeof history - sizeof *history);
    else
        ++current;
    last = current;
    strcpy(history[current], dir->path);
    first = 0;
    select_file("");
}

static enum fs_status open_item(const char *path)
{
    const struct fs_entry *item;
    enum fs_status status = fs_open(path, &item);
    if (status == FS_OK) {
        if (item->directory)
            visit(item);
        else
            open_document(item->path);
    }
    return status;
}

static void go(int step)
{
    if (current + step < 0 || current + step > last)
        return;
    current += step;
    first = 0;
    select_file("");
}

static void parent(void)
{
    char path[FS_PATH_MAX + 1];
    strcpy(path, folder());
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] != '/')
        --n;
    path[n] = '\0';
    open_item(path);
}

static void request(enum operation op)
{
    const struct fs_entry *entry;
    const char *initial = "";
    if (op == PROPERTIES) {
        if (*selection)
            operation = PROPERTIES;
        else
            notify("Select an item first");
        return;
    }
    if (op == ADDRESS)
        initial = folder();
    if (op == REMOVE || op == RENAME || op == PASTE) {
        const char *path = op == PASTE ? clipboard : selection;
        if (!*path || fs_open(path, &entry) != FS_OK) {
            notify(op == PASTE ? "Copy or cut an item first" : "Select an item first");
            return;
        }
        initial = op == REMOVE ? entry->path : entry->name;
    }
    operation = op;
    dialog_start(&dialog, initial);
}

/* Cut remembers only the source path. The file stays in place until
 * commit_dialog gets a successful move from the filesystem. */
static void copy_item(bool move)
{
    const struct fs_entry *item;
    if (!*selection || fs_open(selection, &item) != FS_OK) {
        notify("Select an item first");
        return;
    }
    if (!move && item->directory) {
        notify("Only files can be copied");
        return;
    }
    cut = move;
    strcpy(clipboard, selection);
    notify(move ? "Cut. Paste to move this item" : "Copied. Paste to duplicate the file");
}

static enum fs_status commit_dialog(void)
{
    if (operation == REMOVE) {
        enum fs_status status = fs_remove(dialog.value);
        if (status == FS_OK)
            select_file("");
        return status;
    }
    if (operation != ADDRESS && strchr(dialog.value, '/'))
        return FS_INVALID;
    char path[FS_PATH_MAX + 1];
    enum fs_status status = app_path(path, folder(), dialog.value);
    if (status != FS_OK)
        return status;
    const struct fs_entry *item;
    switch (operation) {
    case ADDRESS:
        return open_item(path);
    case NEW_FILE:
        if (fs_open(path, &item) == FS_OK)
            return FS_EXISTS;
        status = fs_touch(path);
        if (status == FS_OK)
            open_document(path);
        break;
    case NEW_FOLDER:
        status = fs_mkdir(path);
        break;
    case RENAME:
        status = fs_move(selection, path);
        break;
    case PASTE:
        status = cut ? fs_move(clipboard, path) : fs_copy(clipboard, path);
        if (status == FS_OK && cut)
            clipboard[0] = '\0';
        break;
    default:
        return FS_INVALID;
    }
    if (status == FS_OK)
        select_file(path);
    return status;
}

static void modal(struct ui_event e)
{
    static const struct { const char *title, *hint, *button; } options[] = {
        [ADDRESS] = {"Go to path", "Enter a folder or text file path.", "Open"},
        [NEW_FOLDER] = {"New folder", "Name the folder in this directory.", "Create"},
        [NEW_FILE] = {"New text file", "Create a RAM file and open it in Notes.", "Create"},
        [RENAME] = {"Rename", "Choose a new name in this directory.", "Rename"},
        [REMOVE] = {"Delete this item?", "This cannot be undone. Folders must be empty.", "Delete"},
        [PASTE] = {"Paste here", "Use a new name to avoid overwriting files.", "Paste"}
    };
    enum decision result = dialog_event(&dialog, e, operation != REMOVE,
                                        options[operation].title, options[operation].hint,
                                        options[operation].button);
    if (result == WAIT)
        return;
    if (result == ACCEPT) {
        enum fs_status status = commit_dialog();
        if (status != FS_OK) {
            dialog.error = fs_error(status);
            return;
        }
    }
    operation = BROWSE;
}

static const char *storage_status(const char *path)
{
    if (!fs_in_home(path))
        return "RAM only (outside Home)";
    if (!home_writable())
        return home_message();
    if (fs_home_dirty())
        return "Home has unsaved changes";
    return home_generation() ? "Home saved to disk" : "No Home snapshot yet";
}

static void properties(struct ui_event e, const struct fs_entry *item)
{
    /* A 255-character canonical path fits on six 9 px monospace lines. */
    enum { COLS = 46, WIDTH = 474 };
    int length = (int)strlen(item->path);
    int lines = (length + COLS - 1) / COLS;
    int height = 216 + 17 * lines;
    int x = e.area.x + (e.area.w - WIDTH) / 2;
    int y = e.area.y + (e.area.h - height) / 2;
    struct rect done = {x + WIDTH - 108, y + height - 48, 90, 32};
    if ((e.action == CLICK && inside(done, e.x, e.y)) ||
        (e.action == KEY && (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER || e.key == KEY_ESC)))
        operation = BROWSE;
    if (e.action != DRAW)
        return;

    shade(e.area, 0, 98);
    round_box((struct rect){x - 1, y - 1, WIDTH + 2, height + 2}, 11, BORDER);
    round_box((struct rect){x, y, WIDTH, height}, 10, PANEL);
    text(x + 18, y + 16, BOLD, INK, "Properties");
    text(x + WIDTH - 62, y + 17, SMALL, DIM, "Ctrl+I");
    round_box((struct rect){x + 18, y + 44, WIDTH - 36, 16 + 17 * lines}, 5, BG);
    for (int i = 0; i < length; i += COLS) {
        char part[COLS + 1];
        int n = length - i < COLS ? length - i : COLS;
        memcpy(part, item->path + i, n);
        part[n] = '\0';
        text(x + 29, y + 53 + 17 * (i / COLS), MONO, INK, part);
    }

    char size[32];
    if (item->directory) {
        size_t cursor = 0, count = 0;
        while (fs_next(item, &cursor))
            ++count;
        format(size, sizeof size, "%zu item%s", count, count == 1 ? "" : "s");
    } else {
        format(size, sizeof size, "%zu byte%s", item->size, item->size == 1 ? "" : "s");
    }
    const char *kind = item->directory ? "Folder" :
                       paint_recognizes(item->path) ? "Paint drawing (XPM2)" : "Text file";
    const struct { const char *label, *value; } fields[] = {
        {"Type", kind},
        {item->directory ? "Contents" : "Size", size},
        {"Access", item->read_only ? "Read only" : "Read and write"},
        {"Storage", storage_status(item->path)}
    };
    for (size_t i = 0; i < COUNT(fields); ++i) {
        int top = y + 72 + 17 * lines + 24 * (int)i;
        text(x + 18, top + 1, SMALL, MUTED, fields[i].label);
        text(x + 117, top, BODY, INK, fields[i].value);
    }
    button(done, "Done", true);
}

static void sort_by(enum sort_column next)
{
    descending = next == column && !descending;
    column = next;
    first = 0;
    reveal = *selection != '\0';
}

static bool before(const struct fs_entry *a, const struct fs_entry *b)
{
    if (a->directory != b->directory)
        return a->directory;
    /* Folders stay first. Size ties, including folders, use ascending names. */
    if (column == SIZE && !a->directory && a->size != b->size)
        return descending ? a->size > b->size : a->size < b->size;
    int order = strcmp(a->name, b->name);
    return column == NAME && descending ? order > 0 : order < 0;
}

/* Reopen on each event. A terminal command can rename or remove a directory
 * between frames, invalidating previously borrowed entries. */
static int list(const struct fs_entry **items, int *selected)
{
    const struct fs_entry *dir;
    if (fs_open(folder(), &dir) != FS_OK || !dir->directory) {
        current = last = first = 0;
        strcpy(history[0], FS_HOME);
        select_file("");
        operation = BROWSE;
        notify("Folder moved or removed. Returned to Home");
        if (fs_open(folder(), &dir) != FS_OK)
            return 0;
    }
    size_t cursor = 0;
    int n = 0;
    const struct fs_entry *item;
    while ((item = fs_next(dir, &cursor))) {
        int pos = n++;
        while (pos > 0 && before(item, items[pos - 1])) {
            items[pos] = items[pos - 1];
            --pos;
        }
        items[pos] = item;
    }
    for (int i = 0; i < n; ++i)
        if (strcmp(items[i]->path, selection) == 0)
            *selected = i;
    if (*selected < 0) {
        if (operation == PROPERTIES) {
            operation = BROWSE;
            notify("Item moved or removed");
        }
        select_file("");
    }
    return n;
}

static void key(struct ui_event e, const struct fs_entry **items, int count, int index, int rows)
{
    if (e.mods & MOD_CTRL) {
        switch (e.key) {
        case KEY_N: request((e.mods & MOD_SHIFT) ? NEW_FOLDER : NEW_FILE); break;
        case KEY_L: request(ADDRESS); break;
        case KEY_F: if (!e.repeat) search_folder(folder()); break;
        case KEY_I: request(PROPERTIES); break;
        case KEY_C: copy_item(false); break;
        case KEY_X: copy_item(true); break;
        case KEY_V: request(PASTE); break;
        default: break;
        }
        return;
    }
    switch (e.key) {
    case KEY_BACKSPACE: parent(); return;
    case KEY_LEFT: go(-1); return;
    case KEY_RIGHT: go(1); return;
    case KEY_F2: request(RENAME); return;
    case KEY_F3: sort_by(descending ? (column == NAME ? SIZE : NAME) : column); return;
    case KEY_DELETE: request(REMOVE); return;
    case KEY_ESC: select_file(""); return;
    case KEY_ENTER:
    case KEY_NUM_ENTER:
        if (index >= 0)
            open_item(items[index]->path);
        return;
    case KEY_UP: --index; break;
    case KEY_DOWN: ++index; break;
    case KEY_PAGE_UP: index -= rows; break;
    case KEY_PAGE_DOWN: index += rows; break;
    case KEY_HOME: index = 0; break;
    case KEY_END: index = count - 1; break;
    default: return;
    }
    if (!count)
        return;
    if (index < 0)
        index = 0;
    if (index >= count)
        index = count - 1;
    select_file(items[index]->path);
}

static bool control(struct ui_event e, struct rect r, const char *name, bool enabled)
{
    if (e.action == DRAW) {
        if (enabled)
            button(r, name, false);
        else
            label(r, BODY, DIM, name);
    }
    return enabled && e.action == CLICK && inside(r, e.x, e.y);
}

static void toolbar(struct ui_event e)
{
    struct rect a = e.area;
    int x = a.x + 12, y = a.y + 10;
    if (control(e, (struct rect){x, y, 31, 30}, "<", current > 0))
        go(-1);
    if (control(e, (struct rect){x + 36, y, 31, 30}, ">", current < last))
        go(1);
    if (control(e, (struct rect){x + 72, y, 43, 30}, "Up", folder()[1]))
        parent();
    struct rect path = {x + 121, y, a.w - 379, 30};
    if (e.action == DRAW) {
        round_box(path, 6, hovered(path) ? RAISED : PANEL);
        const char *visible = folder();
        while (*visible && measure(BODY, visible) > path.w - 18)
            ++visible;
        text(path.x + 9, y + 7, BODY, INK, visible);
    } else if (e.action == CLICK && inside(path, e.x, e.y)) {
        request(ADDRESS);
    }
    if (control(e, (struct rect){a.x + a.w - 239, y, 55, 30}, "Find", true))
        search_folder(folder());
    if (control(e, (struct rect){a.x + a.w - 178, y, 88, 30}, "+ Folder", true))
        request(NEW_FOLDER);
    if (control(e, (struct rect){a.x + a.w - 84, y, 72, 30}, "+ File", true))
        request(NEW_FILE);
}

static void actions(struct ui_event e, int selected)
{
    int x = e.area.x + 12, y = e.area.y + e.area.h - 40;
    bool has_item = selected >= 0;
    if (control(e, (struct rect){x, y, 62, 30}, "Open", has_item))
        open_item(selection);
    if (control(e, (struct rect){x + 68, y, 77, 30}, "Rename", has_item))
        request(RENAME);
    if (control(e, (struct rect){x + 151, y, 68, 30}, "Delete", has_item))
        request(REMOVE);
    if (control(e, (struct rect){x + 225, y, 76, 30}, "Info", has_item))
        request(PROPERTIES);
    x = e.area.x + e.area.w - 203;
    if (control(e, (struct rect){x, y, 61, 30}, "Copy", has_item))
        copy_item(false);
    if (control(e, (struct rect){x + 67, y, 51, 30}, "Cut", has_item))
        copy_item(true);
    if (control(e, (struct rect){x + 124, y, 67, 30}, "Paste", clipboard[0]))
        request(PASTE);
}

static void sidebar(struct ui_event e, int count)
{
    static const struct { const char *name, *path; } links[] = {
        {"Home", FS_HOME}, {"Guides", "/docs"}, {"Temp", "/temp"}, {"Root", "/"}
    };
    struct rect a = e.area;
    if (e.action == DRAW) {
        line(a.x + 122, a.y + 51, a.x + 122, a.y + a.h - 51, PANEL);
        text(a.x + 22, a.y + 60, SMALL, DIM, "PLACES");
        const char *storage = !home_writable() || !fs_in_home(folder()) ? "RAM only" :
                              fs_home_dirty() ? "In RAM" :
                              home_generation() ? "On disk" : "No snapshot";
        text(a.x + 22, a.y + a.h - 103, SMALL, MUTED, storage);
        char status[24];
        format(status, sizeof status, "%d item%s", count, count == 1 ? "" : "s");
        text(a.x + 22, a.y + a.h - 80, SMALL, DIM, status);
    }
    if (control(e, (struct rect){a.x + 10, a.y + a.h - 144, 102, 30}, "Storage", true))
        open_storage();
    for (size_t i = 0; i < COUNT(links); ++i) {
        struct rect r = {a.x + 10, a.y + 84 + (int)i * 32, 102, 30};
        if (e.action == DRAW) {
            bool active = strcmp(links[i].path, folder()) == 0;
            if (hovered(r) || active)
                round_box(r, 5, active ? RAISED : PANEL);
            text(r.x + 12, r.y + 7, BODY, active ? accent : MUTED, links[i].name);
        } else if (e.action == CLICK && inside(r, e.x, e.y)) {
            open_item(links[i].path);
        }
    }
}

static void heading(struct ui_event e, struct rect r, enum sort_column field, const char *title)
{
    if (e.action == CLICK && inside(r, e.x, e.y))
        sort_by(field);
    if (e.action != DRAW)
        return;
    if (hovered(r))
        round_box(r, 5, PANEL);
    text(r.x + 12, r.y + 6, SMALL, field == column ? accent : DIM, title);
    if (field == column) {
        int x = r.x + 19 + measure(SMALL, title);
        int y = r.y + 12;
        int d = descending ? 2 : -2;
        line(x, y - d, x + 4, y + d, accent);
        line(x + 4, y + d, x + 8, y - d, accent);
        text(x + 16, r.y + 6, SMALL, DIM, "F3");
    }
}

static void row(struct ui_event e, struct rect r, const struct fs_entry *item, bool selected)
{
    if (e.action == CLICK && inside(r, e.x, e.y)) {
        if (selected)
            open_item(item->path);
        else
            select_file(item->path);
        return;
    }
    if (e.action != DRAW)
        return;
    if (selected || hovered(r))
        round_box(r, 5, selected ? RAISED : PANEL);
    int x = r.x + 10, y = r.y + 7;
    if (item->directory) {
        round_box((struct rect){x, y, 9, 6}, 2, accent);
        round_box((struct rect){x, y + 3, 17, 11}, 2, accent);
    } else {
        round_box((struct rect){x + 2, y, 12, 15}, 2, MUTED);
        line(x + 5, y + 5, x + 11, y + 5, PANEL);
        line(x + 5, y + 8, x + 10, y + 8, PANEL);
    }
    struct rect old = clip_to((struct rect){x + 26, y, r.w - 149, 18});
    text(x + 26, y, BODY, INK, item->name);
    restore_clip(old);
    char size[24];
    format(size, sizeof size, "%zu B", item->size);
    text(r.x + r.w - 105, y + 1, SMALL, item->read_only ? DIM : MUTED,
         item->directory ? "Folder" : size);
    if (item->read_only)
        text(r.x + r.w - 31, y + 1, SMALL, DIM, "RO");
}

bool files_ui(struct ui_event e)
{
    if (e.action == CLOSE) {
        operation = BROWSE;
        return true;
    }
    const struct fs_entry *items[FS_MAX_ENTRIES];
    int selected = -1;
    bool was_modal = operation != BROWSE;
    int count = list(items, &selected);
    if (was_modal && e.action != DRAW) {
        if (operation == PROPERTIES)
            properties(e, items[selected]);
        else if (operation != BROWSE)
            modal(e);
        return true;
    }
    struct rect a = e.area;
    int rows = (a.h - 136) / ROW_HEIGHT;
    if (rows < 1)
        rows = 1;
    if (reveal && selected >= 0) {
        if (first > selected)
            first = selected;
        if (selected >= first + rows)
            first = selected - rows + 1;
        reveal = false;
    }
    if (e.action == SCROLL)
        first -= e.wheel * 3;
    if (first > count - rows)
        first = count - rows;
    if (first < 0)
        first = 0;
    if (e.action == KEY) {
        key(e, items, count, selected, rows);
        return true;
    }

    if (e.action == DRAW) {
        line(a.x, a.y + 50, a.x + a.w - 1, a.y + 50, PANEL);
        line(a.x, a.y + a.h - 51, a.x + a.w - 1, a.y + a.h - 51, PANEL);
        if (!count)
            label((struct rect){a.x + 123, a.y + 80, a.w - 123, a.h - 136},
                  BODY, MUTED, "Empty folder");
        if (count > rows) {
            int total = ROW_HEIGHT * rows;
            round_box((struct rect){a.x + a.w - 8, a.y + 80 + first * total / count,
                                    4, total * rows / count}, 2, BORDER);
        }
    }
    toolbar(e);
    sidebar(e, count);
    actions(e, selected);
    heading(e, (struct rect){a.x + 133, a.y + 54, a.w - 264, 25}, NAME, "NAME");
    heading(e, (struct rect){a.x + a.w - 131, a.y + 54, 117, 25}, SIZE, "SIZE");
    for (int i = 0; i < rows && first + i < count; ++i) {
        struct rect r = {a.x + 133, a.y + 80 + i * ROW_HEIGHT, a.w - 147, ROW_HEIGHT};
        row(e, r, items[first + i], selected == first + i);
    }
    if (e.action == DRAW) {
        if (operation == PROPERTIES)
            properties(e, items[selected]);
        else if (operation != BROWSE)
            modal(e);
    }
    return true;
}
