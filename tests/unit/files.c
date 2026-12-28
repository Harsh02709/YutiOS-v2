#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/fs.h>
#include <yuti/graphics.h>

/* Dispatch UI events without the window manager. Rendering is exercised in
 * QEMU; these tests observe the actual files, index and lifecycle decisions. */
static struct rect area = {27, 60, 530, 340};
static bool (*ui)(struct ui_event) = files_ui;
static unsigned closed;
static char labels[4096], path_lines[FS_PATH_MAX + 1];
uint32_t accent = 0xffaf43;

void open_document(const char *path)
{
    assert(notes_load(path));
    ui = notes_ui;
}

void close_app(enum app app)
{
    assert(app == NOTES);
    assert(notes_ui((struct ui_event){.action = CLOSE, .area = area}));
    ++closed;
}

static unsigned stats_calls;
const char *user_wc(const char *text, size_t length)
{
    assert(length == 3 && !memcmp(text, "abc", length));
    ++stats_calls;
    return "0 lines, 1 word, 3 bytes";
}
const char *user_letters(const char *text, size_t length)
{
    assert(length == 3 && !memcmp(text, "abc", length));
    ++stats_calls;
    return "3 letters, 3 distinct, top a (1)";
}
void open_storage(void) { assert(false); }
static unsigned searches;
void search_folder(const char *path)
{
    assert(strcmp(path, FS_HOME "/draft") == 0);
    ++searches;
}
void notify(const char *s) { assert(s); }
bool inside(struct rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}
bool hovered(struct rect r) { (void)r; return false; }
struct rect clip_to(struct rect r) { return r; }
void restore_clip(struct rect r) { (void)r; }
void fill(struct rect r, uint32_t rgb) { (void)r; (void)rgb; }
void shade(struct rect r, uint32_t rgb, unsigned alpha) { assert(alpha < 256); fill(r, rgb); }
void round_box(struct rect r, int radius, uint32_t rgb) { (void)radius; fill(r, rgb); }
void line(int x, int y, int x2, int y2, uint32_t rgb)
{
    (void)x; (void)y; (void)x2; (void)y2; (void)rgb;
}
void circle(int x, int y, int radius, uint32_t rgb) { line(x, y, radius, radius, rgb); }
int measure(enum font font, const char *s) { (void)font; return 9 * (int)strlen(s); }
void text(int x, int y, enum font font, uint32_t rgb, const char *s)
{
    (void)rgb;
    assert(s);
    if (ui != files_ui)
        return;
    size_t used = strlen(labels);
    assert(used + strlen(s) + 2 <= sizeof labels);
    labels[used] = '\n';
    strcpy(labels + used + 1, s);
    if (font == MONO && strstr(labels, "\nProperties\n")) {
        assert(inside(area, x, y) && inside(area, x + measure(MONO, s) - 1, y + 14));
        used = strlen(path_lines);
        assert(used + strlen(s) <= FS_PATH_MAX);
        strcpy(path_lines + used, s);
    }
}
void label(struct rect r, enum font font, uint32_t rgb, const char *s)
{
    text(r.x, r.y, font, rgb, s);
}
void button(struct rect r, const char *s, bool primary) { (void)primary; label(r, BODY, INK, s); }

static void event(struct ui_event e)
{
    e.area = area;
    assert(ui(e));
    labels[0] = path_lines[0] = '\0';
    assert(ui((struct ui_event){.action = DRAW, .area = area}));
}

static void click(int x, int y)
{
    event((struct ui_event){.action = CLICK, .x = area.x + x, .y = area.y + y});
}

static void key(enum key_code code, unsigned mods)
{
    event((struct ui_event){.action = KEY, .key = code, .mods = mods});
}

static void held_enter(enum key_code code)
{
    event((struct ui_event){.action = KEY, .key = code, .ascii = '\n', .repeat = true});
}

static void type(const char *s)
{
    while (*s)
        event((struct ui_event){.action = KEY, .ascii = *s++});
}

static void enter(const char *s)
{
    type(s);
    key(KEY_ENTER, 0);
}

static void expect(const char *path, const char *value)
{
    const struct fs_entry *entry;
    if (!value) {
        assert(fs_open(path, &entry) == FS_NOT_FOUND);
        return;
    }
    assert(fs_open(path, &entry) == FS_OK && !entry->directory);
    assert(strcmp(entry->text, value) == 0);
}

static void workflow(void)
{
    key(KEY_N, MOD_CTRL | MOD_SHIFT);
    enter("draft");
    key(KEY_ENTER, 0);
    key(KEY_F, MOD_CTRL);
    event((struct ui_event){.action = KEY, .key = KEY_F, .mods = MOD_CTRL, .repeat = true});
    click(area.w - 211, 25);
    assert(searches == 2);
    key(KEY_N, MOD_CTRL);
    enter("note");
    assert(ui == notes_ui);
    enter("first");
    type("unique33");
    key(KEY_S, MOD_CTRL);
    expect("draft/note", "first\nunique33");
    struct fs_match match;
    assert(fs_search("unique33", &match, 1) == 1);
    assert(strcmp(match.file->path, FS_HOME "/draft/note") == 0);

    key(KEY_F, MOD_CTRL);
    enter("first");
    type("A");
    key(KEY_Z, MOD_CTRL);
    key(KEY_Y, MOD_CTRL);
    key(KEY_A, MOD_CTRL);
    key(KEY_C, MOD_CTRL);
    key(KEY_END, MOD_CTRL);
    key(KEY_V, MOD_CTRL);
    key(KEY_S, MOD_CTRL | MOD_SHIFT);
    enter("copy");
    expect("copy", "A\nunique33A\nunique33");
    expect("draft/note", "first\nunique33");

    ui = files_ui;
    key(KEY_F2, 0);
    enter("final");
    expect("draft/note", NULL);
    expect("draft/final", "first\nunique33");
    key(KEY_X, MOD_CTRL);
    key(KEY_BACKSPACE, 0);
    key(KEY_V, MOD_CTRL);
    key(KEY_ENTER, 0);
    expect("draft/final", NULL);
    expect("final", "first\nunique33");
    key(KEY_DELETE, 0);
    held_enter(KEY_NUM_ENTER);
    expect("final", "first\nunique33");
    key(KEY_ESC, 0);
    expect("final", "first\nunique33");
    key(KEY_DELETE, 0);
    key(KEY_ENTER, 0);
    expect("final", NULL);
}

static void protect_edits(void)
{
    ui = notes_ui;
    assert(notes_load("copy"));
    type("!");
    assert(!notes_load("/docs/start.txt"));
    held_enter(KEY_ENTER);
    key(KEY_ESC, 0);
    assert(fs_write("copy", "external") == FS_OK);
    key(KEY_S, MOD_CTRL);
    held_enter(KEY_NUM_ENTER);
    key(KEY_ESC, 0);
    expect("copy", "external");
    key(KEY_S, MOD_CTRL);
    key(KEY_ENTER, 0);
    expect("copy", "!A\nunique33A\nunique33");

    event((struct ui_event){.action = CLICK, .x = area.x + 68, .y = area.y + 63});
    event((struct ui_event){.action = DRAG, .x = area.x + 86, .y = area.y + 63});
    event((struct ui_event){.action = RELEASE});
    key(KEY_BACKSPACE, 0);
    assert(!notes_ui((struct ui_event){.action = CLOSE, .area = area}));
    key(KEY_ESC, 0);
    key(KEY_S, MOD_CTRL);
    expect("copy", "\nunique33A\nunique33");
    type("unsaved");
    assert(!notes_ui((struct ui_event){.action = CLOSE, .area = area}));
    held_enter(KEY_ENTER);
    assert(!closed);
    key(KEY_ENTER, 0);
    assert(closed == 1);
    expect("copy", "\nunique33A\nunique33");
}

static void repeat_enter(void)
{
    /* Enter in the editor repeats. Enter in Save As must not also confirm Replace. */
    ui = notes_ui;
    assert(notes_load(NULL));
    assert(fs_write("existing", "original") == FS_OK);
    type("a");
    key(KEY_ENTER, 0);
    held_enter(KEY_ENTER);
    held_enter(KEY_NUM_ENTER);
    type("b");
    key(KEY_S, MOD_CTRL);
    enter("existing");
    held_enter(KEY_ENTER);
    expect("existing", "original");
    key(KEY_NUM_ENTER, 0);
    expect("existing", "a\n\n\nb");
}

static void stale_overwrite(void)
{
    ui = notes_ui;
    assert(fs_write("shared", "original") == FS_OK);
    assert(notes_load("shared"));
    key(KEY_A, MOD_CTRL);
    type("mine");
    assert(fs_write("shared", "edit 1") == FS_OK);
    key(KEY_S, MOD_CTRL);

    /* A fresh confirmation is needed after every intervening edit. */
    assert(fs_write("shared", "edit 2") == FS_OK);
    key(KEY_ENTER, 0);
    expect("shared", "edit 2");
    assert(fs_write("shared", "edit 3") == FS_OK);
    key(KEY_NUM_ENTER, 0);
    expect("shared", "edit 3");
    held_enter(KEY_NUM_ENTER);
    expect("shared", "edit 3");
    key(KEY_ENTER, 0);
    expect("shared", "mine");

    /* Losing a Save As target must not recreate it or redirect future saves. */
    type("!");
    assert(fs_write("other", "external") == FS_OK);
    key(KEY_S, MOD_CTRL | MOD_SHIFT);
    enter("other");
    assert(fs_move("other", "moved") == FS_OK);
    key(KEY_ENTER, 0);
    expect("other", NULL);
    expect("moved", "external");
    key(KEY_ESC, 0);
    key(KEY_S, MOD_CTRL);
    expect("shared", "mine!");
}

static void limits(void)
{
    char lines[FS_TEXT_MAX + 1];
    memset(lines, '\n', FS_TEXT_MAX);
    lines[FS_TEXT_MAX] = '\0';
    assert(fs_write("full", lines) == FS_OK);
    assert(notes_load("full"));
    key(KEY_END, MOD_CTRL);
    type("x");
    key(KEY_S, MOD_CTRL);
    expect("full", lines);
    key(KEY_A, MOD_CTRL);
    type("abcdefghijklmnopqrstuvwxyz");
    key(KEY_S, MOD_CTRL);
    expect("full", "abcdefghijklmnopqrstuvwxyz");
    key(KEY_N, MOD_CTRL);
    type("draft");
    assert(!notes_load("missing"));
    key(KEY_ENTER, 0);
    key(KEY_S, MOD_CTRL);
    enter("survived");
    expect("survived", "draft");
}

static void substitutions(void)
{
    ui = notes_ui;
    const char *initial = "aaa Aaa\naa";
    assert(fs_write("terms", initial) == FS_OK && notes_load("terms"));
    key(KEY_H, MOD_CTRL);
    key(KEY_ENTER, 0); /* Empty needle stays in the first dialog. */
    enter("missing");
    key(KEY_A, MOD_CTRL);
    enter("aa");
    held_enter(KEY_NUM_ENTER);
    enter("b");
    expect("terms", initial);
    key(KEY_S, MOD_CTRL);
    expect("terms", "ba Ab\nb");
    key(KEY_Z, MOD_CTRL);
    key(KEY_S, MOD_CTRL);
    expect("terms", initial);
    key(KEY_H, MOD_CTRL);
    enter("aa");
    key(KEY_ESC, 0);
    key(KEY_H, MOD_CTRL);
    enter("aa");
    enter("aa"); /* An identical substitution must preserve redo. */
    key(KEY_Y, MOD_CTRL);
    key(KEY_S, MOD_CTRL);
    expect("terms", "ba Ab\nb");
    key(KEY_H, MOD_CTRL);
    enter("b");
    enter("");
    key(KEY_S, MOD_CTRL);
    expect("terms", "a A\n");

    char full[FS_TEXT_MAX + 1];
    memset(full, 'x', sizeof full);
    full[0] = 'a';
    full[FS_TEXT_MAX - 1] = 0;
    assert(fs_write("edge", full) == FS_OK && notes_load("edge"));
    key(KEY_H, MOD_CTRL);
    enter("a");
    enter("aa");
    key(KEY_S, MOD_CTRL);
    full[1] = 'a';
    full[FS_TEXT_MAX - 1] = 'x';
    full[FS_TEXT_MAX] = 0;
    expect("edge", full);
    key(KEY_Z, MOD_CTRL);
    key(KEY_H, MOD_CTRL);
    enter("a");
    enter("aaa"); /* 4096 bytes, cancel without consuming history. */
    key(KEY_ESC, 0);
    key(KEY_S, MOD_CTRL);
    full[1] = 'x';
    full[FS_TEXT_MAX - 1] = 0;
    expect("edge", full);
    key(KEY_Y, MOD_CTRL);
    key(KEY_S, MOD_CTRL);
    full[1] = 'a';
    full[FS_TEXT_MAX - 1] = 'x';
    expect("edge", full);
    puts("PASS Notes replace all, blank deletion, case, one-step history and size bounds");
}

static void order(const char *first, const char *second)
{
    const char *a = strstr(labels, first), *b = strstr(labels, second);
    assert(a && b && a < b);
}

static void inspect_files(void)
{
    fs_init();
    ui = files_ui;
    area.h = 368;
    assert(fs_mkdir("folder") == FS_OK);
    assert(fs_touch("folder/child") == FS_OK);
    assert(fs_write("alpha", "longer") == FS_OK);
    assert(fs_write("bravo", "a") == FS_OK);
    assert(fs_write("charlie", "b") == FS_OK);
    assert(fs_write("zebra", "two") == FS_OK);

    key(KEY_HOME, 0);
    order("folder", "alpha");
    click(259, area.h - 25);  /* Info at the minimum window width. */
    assert(!strcmp(path_lines, FS_HOME "/folder"));
    assert(strstr(labels, "Contents\n1 item\n"));
    key(KEY_ESC, 0);
    key(KEY_DOWN, 0);
    click(151, 63);
    order("folder", "zebra");
    order("zebra", "alpha");
    click(area.w - 105, 63);
    order("folder", "bravo");
    order("bravo", "charlie");
    order("charlie", "zebra");
    order("zebra", "alpha");
    key(KEY_I, MOD_CTRL);
    assert(!strcmp(path_lines, FS_HOME "/alpha"));
    assert(strstr(labels, "Text file\nSize\n6 bytes\nAccess\nRead and write"));
    assert(strstr(labels, "RAM only. Files disappear on reboot."));
    key(KEY_DELETE, 0);
    expect("alpha", "longer");
    assert(fs_write("alpha", "!") == FS_OK);
    event((struct ui_event){.action = RELEASE});
    assert(strstr(labels, "Size\n1 byte\n"));
    assert(fs_remove("alpha") == FS_OK);
    key(KEY_N, MOD_CTRL); /* Removal dismisses Properties and absorbs this key. */
    assert(!strstr(labels, "Properties") && !strstr(labels, "New text file"));
    key(KEY_F3, 0);
    order("folder", "zebra");
    order("zebra", "bravo");
    order("bravo", "charlie");
    key(KEY_F3, 0);
    order("bravo", "zebra");

    ui = paint_ui;
    key(KEY_S, MOD_CTRL);
    key(KEY_ENTER, 0);
    ui = files_ui;
    key(KEY_END, 0);
    key(KEY_UP, 0);
    key(KEY_I, MOD_CTRL);
    assert(!strcmp(path_lines, FS_HOME "/sketch.xpm"));
    assert(strstr(labels, "Paint drawing (XPM2)"));
    assert(fs_write("sketch.xpm", "! XPM2\ninvalid") == FS_OK);
    event((struct ui_event){.action = RELEASE});
    assert(strstr(labels, "Text file"));
    key(KEY_ENTER, 0);
    click(55, 128); /* Guides */
    key(KEY_HOME, 0);
    key(KEY_I, MOD_CTRL);
    assert(!strncmp(path_lines, "/docs/", 6));
    assert(strstr(labels, "Read only") && strstr(labels, "RAM only (outside Home)"));
    key(KEY_ESC, 0);
}

static void longest_path(void)
{
    char path[FS_PATH_MAX + 1] = FS_HOME;
    for (int i = 0; i < 3; ++i) {
        size_t n = strlen(path);
        path[n++] = '/';
        memset(path + n, 'a' + i, FS_NAME_MAX);
        path[n + FS_NAME_MAX] = '\0';
        assert(fs_mkdir(path) == FS_OK);
    }
    key(KEY_L, MOD_CTRL);
    enter(path);
    size_t n = strlen(path);
    path[n++] = '/';
    memset(path + n, 'z', FS_PATH_MAX - n);
    path[FS_PATH_MAX] = '\0';
    assert(fs_touch(path) == FS_OK);
    key(KEY_HOME, 0);
    key(KEY_I, MOD_CTRL);
    assert(!strcmp(path_lines, path));
    click(area.w / 2 + 170, area.h / 2 + 125);
    assert(!strstr(labels, "Properties"));
}

static void statistics(void)
{
    ui = notes_ui;
    assert(fs_write("sample", "abcdef") == FS_OK);
    assert(notes_load("sample"));
    for (int i = 0; i < 3; ++i) key(KEY_RIGHT, MOD_SHIFT);
    key(KEY_I, MOD_CTRL);
    assert(stats_calls == 2);
    key(KEY_X, 0);
    key(KEY_ESC, 0);
    assert(stats_calls == 2);
    type("Z");
    key(KEY_S, MOD_CTRL);
    expect("sample", "Zdef");
}

int main(void)
{
    fs_init();
    workflow();
    protect_edits();
    repeat_enter();
    stale_overwrite();
    limits();
    substitutions();
    inspect_files();
    longest_path();
    fs_init();
    statistics();
    puts("PASS Files sorting and properties, Notes edits, search and conflict prompts");
    return 0;
}
