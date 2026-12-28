#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <yuti/fs.h>
#include <yuti/graphics.h>
#include <yuti/home.h>

/* Exercise the event API and real RAM files. Capture the pixel under a
 * chosen point independently of the guest display and window manager. */
static struct rect area = {0,0,650,415};
static int probe_x, probe_y;
static uint32_t color;
static bool closed;
uint32_t accent = 0xffb36b;

bool home_writable(void) { return false; }
void notify(const char *s) { assert(s && *s); }
void close_app(enum app app) {
    assert(app == PAINT);
    closed = paint_ui((struct ui_event){.action=CLOSE});
}

bool inside(struct rect b, int x, int y) {
    return x >= b.x && x < b.x+b.w && y >= b.y && y < b.y+b.h;
}
bool hovered(struct rect b) { (void)b; return false; }
static struct rect clip = {0,0,1920,1080};
struct rect clip_to(struct rect b) { struct rect old = clip; clip = b; return old; }
void restore_clip(struct rect b) { clip = b; }
void fill(struct rect b, uint32_t rgb) {
    if (inside(clip,probe_x,probe_y) && inside(b,probe_x,probe_y)) color = rgb;
}
void round_box(struct rect b, int r, uint32_t rgb) { (void)r; fill(b,rgb); }
void circle(int x, int y, int r, uint32_t c) { fill((struct rect){x,y,r,r},c); }
void line(int x, int y, int x2, int y2, uint32_t c) { fill((struct rect){x,y,x2-x,y2-y},c); }
void shade(struct rect b, uint32_t c, unsigned a) { (void)a; fill(b,c); }
void text(int x, int y, enum font f, uint32_t c, const char *s) {
    (void)x; (void)y; (void)f; (void)c; assert(s);
}
void label(struct rect b, enum font f, uint32_t c, const char *s) { text(b.x,b.y,f,c,s); }
void button(struct rect b, const char *s, bool hot) { label(b, BODY, hot ? accent : BG, s); }

static uint32_t pixel(int x, int y) {
    probe_x = x;
    probe_y = y;
    color = 0;
    assert(paint_ui((struct ui_event){.action=DRAW,.area=area}));
    return color;
}

static void point(enum action a, int x, int y) {
    assert(paint_ui((struct ui_event){.action=a,.area=area,.x=x,.y=y}));
}

static void click(int x, int y) {
    point(CLICK,x,y);
    point(RELEASE,x,y);
}

static void key(enum key_code key, unsigned mods) {
    assert(paint_ui((struct ui_event){.action=KEY,.area=area,.key=key,.mods=mods}));
}

static void held_enter(enum key_code code) {
    assert(paint_ui((struct ui_event){.action=KEY,.area=area,.key=code,.ascii='\n',.repeat=true}));
}

static void type(const char *s) {
    while (*s) assert(paint_ui((struct ui_event){.action=KEY,.area=area,.ascii=*s++}));
}

enum { PAPER = 0xfff7e9, INK_COLOR = 0x24212a, ORANGE = 0xe87842 };

static void borders(void) {
    /* Leaving and returning must not drag ink along the edge of the paper. */
    point(CLICK,200,100);
    point(DRAG,60,100);
    point(DRAG,60,300);
    point(RELEASE,200,300);
    assert(pixel(118,100) == INK_COLOR && pixel(118,300) == INK_COLOR);
    assert(pixel(118,200) == PAPER);
    key(KEY_Z, MOD_CTRL);
    assert(pixel(118,100) == PAPER && pixel(118,300) == PAPER);
}

static void shapes(void) {
    type("4");
    key(KEY_R, 0);
    point(CLICK,400,300);
    point(DRAG,140,100);
    assert(pixel(140,200) == ORANGE && pixel(250,200) == PAPER);
    point(RELEASE,200,150);
    assert(pixel(140,200) == PAPER && pixel(200,200) == ORANGE);
    assert(pixel(300,150) == ORANGE && pixel(400,200) == ORANGE);
    assert(pixel(300,300) == ORANGE && pixel(300,200) == PAPER);
    key(KEY_F, 0);
    type("1");
    click(300,200);
    assert(pixel(300,200) == INK_COLOR && pixel(140,200) == PAPER);
    key(KEY_Z, MOD_CTRL);
    key(KEY_E, 0);
    assert(paint_ui((struct ui_event){.action=CLICK,.area=area,.x=200,.y=200,.mods=MOD_CTRL}));
    point(RELEASE,200,200);
    key(KEY_Z, MOD_CTRL | MOD_SHIFT); /* picking ink must preserve redo */
    assert(pixel(300,200) == INK_COLOR);
    click(140,200); /* picking while erasing switches back to pencil */
    assert(pixel(140,200) == ORANGE);
    key(KEY_DELETE, 0);
    type("1");
}

static void history(void) {
    for (int i = 0; i < 20; ++i) click(150+12*i,200);
    for (int i = 0; i < 20; ++i) key(KEY_Z, MOD_CTRL);
    assert(pixel(198,200) == INK_COLOR && pixel(210,200) == PAPER);
    click(198,200); /* a no-op must not evict the redo branch */
    key(KEY_Y, MOD_CTRL);
    assert(pixel(210,200) == INK_COLOR);
    click(150,300);
    key(KEY_Y, MOD_CTRL);
    assert(pixel(150,300) == INK_COLOR && pixel(222,200) == PAPER);
    key(KEY_DELETE, 0);
}

static void gestures(void) {
    assert(pixel(280,200) == PAPER);
    point(CLICK,140,200);
    point(DRAG,400,200);
    point(RELEASE,585,200);
    assert(pixel(280,200) == INK_COLOR && pixel(580,200) == INK_COLOR);
    key(KEY_Z, MOD_CTRL);
    assert(pixel(280,200) == PAPER && pixel(580,200) == PAPER);
    key(KEY_Y, MOD_CTRL);
    assert(pixel(280,200) == INK_COLOR);
    key(KEY_E, 0);
    click(280,200);
    assert(pixel(280,200) == PAPER && pixel(268,200) == INK_COLOR);
    key(KEY_DELETE, 0);
    click(156,389); /* fourth ink swatch */
    click(49,101); /* straight line */
    point(CLICK,118,54);
    point(DRAG,118,350);
    assert(pixel(119,220) == ORANGE);
    point(RELEASE,800,54);
    assert(pixel(119,220) == PAPER && pixel(628,54) == ORANGE);
    key(KEY_F, 0);
    type("1");
    click(150,254);
    assert(pixel(220,60) == ORANGE);
    assert(pixel(626,360) == INK_COLOR && pixel(120,56) == ORANGE);
    key(KEY_DELETE, 0);
    click(275,200); /* all 3840 pixels in one flood */
    assert(pixel(118,54) == INK_COLOR && pixel(628,360) == INK_COLOR);
    key(KEY_DELETE, 0);
    key(KEY_P, 0);
    click(85,345); /* large brush clipped at the border */
    click(118,54);
    assert(pixel(120,67) == INK_COLOR && pixel(142,54) == PAPER);
}

static void files(void) {
    const struct fs_entry *entry;
    key(KEY_S, MOD_CTRL);
    key(KEY_ENTER, 0);
    assert(fs_open("sketch.xpm",&entry) == FS_OK);
    assert(entry->size == 4038 && !strncmp(entry->text,"! XPM2\n80 48 11 1\n",18));
    char good[FS_TEXT_MAX+1];
    strcpy(good,entry->text);
    assert(paint_ui((struct ui_event){.action=CLOSE}));
    assert(pixel(120,67) == PAPER);
    /* A non-XPM name can hold a valid drawing. Exact matches also
     * prevent an unrelated .xpm sibling from opening silently. */
    assert(fs_copy("sketch.xpm", "alias.txt") == FS_OK);
    key(KEY_O, MOD_CTRL);
    type("alias.txt");
    key(KEY_ENTER, 0);
    assert(pixel(120,67) == INK_COLOR);
    assert(paint_ui((struct ui_event){.action=CLOSE}));
    assert(fs_remove("alias.txt") == FS_OK);
    assert(fs_write("sketch", "ordinary note") == FS_OK);
    key(KEY_O, MOD_CTRL);
    type("sketch");
    key(KEY_ENTER, 0);
    assert(pixel(120,67) == PAPER);
    assert(fs_remove("sketch") == FS_OK);
    key(KEY_O, MOD_CTRL);
    type("sketch");
    key(KEY_ENTER, 0);
    assert(pixel(120,67) == INK_COLOR);

    /* The saved copy must survive invalid reads and abandoned replacements. */
    assert(fs_write("bad.xpm", "not an image") == FS_OK);
    assert(!paint_load("bad.xpm"));
    assert(!paint_recognizes(NULL) && !paint_recognizes("bad.xpm"));
    assert(paint_recognizes("sketch.xpm"));
    good[150] = '?';
    assert(fs_write("bad.xpm",good) == FS_OK);
    assert(!paint_recognizes("bad.xpm"));
    assert(!paint_load("bad.xpm"));
    assert(pixel(120,67) == INK_COLOR);
    key(KEY_DELETE,0);
    assert(!paint_load("sketch.xpm"));
    held_enter(KEY_ENTER);
    key(KEY_ESC,0);
    assert(pixel(120,67) == PAPER);
    assert(!paint_ui((struct ui_event){.action=CLOSE}));
    key(KEY_ESC,0);
    assert(fs_write("sketch.xpm", "external edit") == FS_OK);
    key(KEY_S, MOD_CTRL);
    held_enter(KEY_NUM_ENTER);
    key(KEY_ESC,0);
    assert(fs_open("sketch.xpm",&entry) == FS_OK && !strcmp(entry->text,"external edit"));
    key(KEY_S, MOD_CTRL);
    assert(fs_write("sketch.xpm", "later edit") == FS_OK);
    key(KEY_ENTER,0); /* a stale Replace dialog cannot authorize another edit */
    assert(fs_open("sketch.xpm",&entry) == FS_OK && !strcmp(entry->text,"later edit"));
    key(KEY_ENTER,0);
    assert(paint_recognizes("sketch.xpm"));
    key(KEY_S, MOD_CTRL | MOD_SHIFT);
    type("new");
    key(KEY_ENTER,0);
    assert(fs_open("new.xpm",&entry) == FS_OK);
    assert(fs_write("new.xpm","outside") == FS_OK);
    key(KEY_S,MOD_CTRL);
    assert(fs_move("new.xpm","renamed") == FS_OK);
    key(KEY_ENTER,0);
    assert(fs_open("new.xpm",&entry) == FS_NOT_FOUND);
    assert(fs_open("renamed",&entry) == FS_OK && !strcmp(entry->text,"outside"));
    key(KEY_ESC,0);
    assert(!paint_load("missing.xpm"));
    area = (struct rect){20,30,530,340};
    click(230,242);
    assert(pixel(230,242) == INK_COLOR);
    assert(!paint_ui((struct ui_event){.action=CLOSE}));
    held_enter(KEY_ENTER);
    assert(!closed);
    key(KEY_ENTER,0);
    assert(closed && pixel(230,242) == PAPER);
}

static void compact(void) {
    type("1");
    area = (struct rect){20,30,530,340};
    click(47,300); /* smallest brush */
    click(76,210); /* rectangle in compact toolbar */
    point(CLICK,220,150);
    point(RELEASE,460,230);
    assert(pixel(320,150) == INK_COLOR && pixel(320,190) == PAPER);
    click(76,240); /* Clear leaves the nearby brush selector alone */
    assert(pixel(320,150) == PAPER);
    key(KEY_Z, MOD_CTRL);
    assert(pixel(320,150) == INK_COLOR && pixel(320,190) == PAPER);
}

static void viewer(void) {
    fs_init();
    area = (struct rect){0,0,650,415};
    click(24,345); /* one-pixel brush */
    click(245,143);
    key(KEY_S, MOD_CTRL);
    type("first");
    key(KEY_ENTER,0);
    assert(fs_write("foreign.xpm","! XPM2\n") == FS_OK);
    assert(fs_mkdir("folder") == FS_OK);
    assert(fs_copy("first.xpm","folder/hidden.xpm") == FS_OK);

    /* Fit, zoom around center, pan with keys and mouse, then reset.
     * A zoomed image must stay inside the viewport even when dragged. */
    click(590,390);
    assert(paint_ui((struct ui_event){.action=KEY,.area=area,.key=KEY_V,.repeat=true}));
    assert(pixel(192,140) == INK_COLOR);
    type("+");
    assert(pixel(60,72) == INK_COLOR && pixel(192,140) == PAPER);
    assert(pixel(220,37) == 0);
    key(KEY_LEFT,0);
    assert(pixel(137,72) == INK_COLOR);
    point(CLICK,250,100);
    point(DRAG,260,170);
    point(RELEASE,260,170);
    assert(pixel(147,142) == INK_COLOR);
    click(570,28); /* Fit */
    assert(pixel(192,140) == INK_COLOR);
    assert(paint_ui((struct ui_event){.action=SCROLL,.area=area,.wheel=1}));
    assert(pixel(60,72) == INK_COLOR);
    type("++++");
    point(CLICK,300,170);
    point(DRAG,-10000,10000);
    point(RELEASE,300,170);
    assert(pixel(15,54) == PAPER && pixel(634,360) == PAPER);
    type("0");
    assert(pixel(192,140) == INK_COLOR);
    key(KEY_V,0);

    key(KEY_F,0);
    type("4");
    click(265,278);
    key(KEY_S, MOD_CTRL | MOD_SHIFT);
    type("second");
    key(KEY_ENTER,0);
    key(KEY_DELETE,0); /* dirty editor */
    key(KEY_V,0);
    assert(pixel(192,140) == PAPER);
    key(KEY_PAGE_DOWN,0); /* wrap to first */
    assert(pixel(192,140) == INK_COLOR && pixel(270,240) == PAPER);
    click(110,26); /* skip malformed and nested drawings */
    assert(pixel(270,240) == ORANGE);
    key(KEY_PAGE_UP,0);
    assert(pixel(270,240) == PAPER);
    click(44,26);
    assert(pixel(270,240) == ORANGE);
    key(KEY_ESC,0);
    assert(pixel(245,143) == PAPER);
    key(KEY_Z, MOD_CTRL);
    assert(pixel(265,278) == ORANGE); /* history intact */

    key(KEY_DELETE,0);
    key(KEY_V,0);
    key(KEY_PAGE_DOWN,0);
    key(KEY_ENTER,0);
    held_enter(KEY_ENTER);
    key(KEY_ESC,0); /* veto replacing edits */
    assert(pixel(245,143) == PAPER && !paint_ui((struct ui_event){.action=CLOSE}));
    key(KEY_ESC,0);
    key(KEY_V,0);
    key(KEY_PAGE_DOWN,0);
    click(580,389); /* Edit file */
    const struct fs_entry *other;
    assert(fs_open("second.xpm",&other) == FS_OK);
    assert(fs_write("first.xpm",other->text) == FS_OK);
    key(KEY_ENTER,0); /* replacement during the discard prompt */
    assert(pixel(245,143) == PAPER && !paint_ui((struct ui_event){.action=CLOSE}));
    key(KEY_ESC,0);
    assert(fs_open("folder/hidden.xpm",&other) == FS_OK);
    assert(fs_write("first.xpm",other->text) == FS_OK);
    key(KEY_V,0);
    key(KEY_PAGE_DOWN,0);
    click(580,389);
    key(KEY_ENTER,0);
    assert(pixel(245,143) == INK_COLOR && pixel(265,278) == PAPER);
    key(KEY_V,0);
    key(KEY_PAGE_DOWN,0);
    /* Same path, different valid picture. Never edit unseen replacement bytes. */
    assert(fs_open("second.xpm",&other) == FS_OK);
    char altered[FS_TEXT_MAX+1];
    strcpy(altered,other->text);
    altered[150] = '.'; /* replace only the top-left pixel */
    assert(fs_write("second.xpm",altered) == FS_OK && paint_recognizes("second.xpm"));
    key(KEY_ENTER,0);
    assert(pixel(265,278) == PAPER);
    key(KEY_V,0);
    key(KEY_PAGE_DOWN,0);
    assert(fs_remove("second.xpm") == FS_OK);
    assert(pixel(270,240) == ORANGE); /* preview is owned */
    key(KEY_ENTER,0); /* stale path must not be loaded */
    assert(pixel(265,278) == PAPER);
    assert(paint_ui((struct ui_event){.action=CLOSE}));
}

int main(void) {
    fs_init();
    borders();
    shapes();
    history();
    gestures();
    files();
    viewer();
    compact();
    puts("PASS Paint clipped strokes, rectangles, ink pickup, fill, history, XPM2, conflicts, dirty close and viewer");
}
