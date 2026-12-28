#include <string.h>
#include <yuti/identity.h>
#include <yuti/calc.h>
#include <yuti/clipboard.h>
#include <yuti/graphics.h>
#include <yuti/log.h>
#include <yuti/memory.h>
#include <yuti/terminal.h>
#include <yuti/home.h>
#include <yuti/fs.h>
#include <yuti/user.h>

_Static_assert(FS_TEXT_MAX <= USER_INPUT_MAX, "user file input limit");

enum { LINES = 256, COLS = 160, CELL = 9, LEADING = 20 };
enum tone { OUTPUT, INPUT, RESULT, ERROR, HINT };
static struct entry {
    enum tone tone;
    int length;
    char data[COLS];
} scrollback[LINES];
static char command[TERMINAL_LINE_MAX+1], draft[sizeof command];
static int row, available, scroll, pos, age = -1;
static bool started;

/* Attach style at the source. A file or echo can print any prompt text. */
static void append(const char *s, enum tone tone) {
    struct entry *entry = &scrollback[row];
    while (*s) {
        if (*s == '\n' || entry->length == COLS) {
            row = (row+1)%LINES;
            if (available < LINES-1) available++;
            entry = &scrollback[row];
            entry->length = 0;
        }
        if (*s != '\n') {
            if (!entry->length) entry->tone = tone;
            entry->data[entry->length++] = *s;
        }
        ++s;
    }
}

void terminal_output(const char *s) {
    append(s,OUTPUT);
}

static void print(enum tone tone, const char *fmt, ...) {
    char buffer[256];
    va_list args;
    va_start(args,fmt);
    vformat(buffer,sizeof buffer,fmt,args);
    va_end(args);
    append(buffer,tone);
    terminal_output("\n");
}

/* The shell checks the command and arguments in terminal.c. This side
 * connects it to hardware counters, the calculator and user programs. */
bool terminal_system(const char *cmd, const char *args) {
    char cpu[49], result[64];
    struct memory_stats m = memory_stats();
    struct rtc_time t;
    cpu_brand(cpu);
    if (!strcmp(cmd,"clear")) {
        row = available = scroll = 0;
        scrollback[0].length = 0;
    } else if (!strcmp(cmd,"about") || !strcmp(cmd,"version")) {
        print(OUTPUT,"Yuti OS 0.1   /   x86-64");
        print(HINT,YUTI_CREDIT);
    } else if (!strcmp(cmd,"sysinfo")) {
        print(OUTPUT,"Yuti OS 0.1   /   %s   /   %d x %d",cpu,width,height);
        print(OUTPUT,"%zu KiB free   /   uptime %lu s",m.free_pages*4,ticks()/TICKS_PER_SECOND);
        print(OUTPUT,"IRQs: timer %lu, keyboard %lu, mouse %lu",irq_count(0),irq_count(1),irq_count(12));
    } else if (!strcmp(cmd,"memory")) {
        print(OUTPUT,"%zu / %zu KiB free; heap %zu bytes",m.free_pages*4,m.total_pages*4,m.heap_bytes);
    } else if (!strcmp(cmd,"cpu")) print(OUTPUT,"%s",cpu);
    else if (!strcmp(cmd,"uptime")) print(OUTPUT,"%lu seconds",ticks()/TICKS_PER_SECOND);
    else if (!strcmp(cmd,"run"))
        print(OUTPUT,"%s", !strcmp(args,"hello") ? user_hello() :
                    !strcmp(args,"duet") ? user_duet() :
                    "Use run hello, run duet, wc path or letters path");
    else if (!strcmp(cmd,"wc") || !strcmp(cmd,"letters")) {
        const struct fs_entry *file;
        enum fs_status status = fs_open(args,&file);
        if (status == FS_OK && file->directory) status = FS_IS_DIR;
        if (status != FS_OK) print(ERROR,"%s: %s",cmd,fs_error(status));
        else if (!strcmp(cmd,"letters")) print(OUTPUT,"%s",user_letters(file->text,file->size));
        else print(OUTPUT,"%s",user_wc(file->text,file->size));
    } else if (!strcmp(cmd,"calc")) {
        bool ok = calc_eval(args,result);
        print(ok ? RESULT : ERROR,"%s%s",ok ? "= " : "Error: ",result);
    } else if (!strcmp(cmd,"reboot")) reboot();
    else if (!strcmp(cmd,"shutdown")) shutdown();
    else if (!strcmp(cmd,"date") && rtc_read(&t)) print(OUTPUT,"%u-%02u-%02u",t.year,t.month,t.day);
    else if (!strcmp(cmd,"time") && rtc_read(&t)) print(OUTPUT,"%02u:%02u:%02u",t.hour,t.minute,t.second);
    else return false;
    return true;
}

static void edit(struct ui_event e) {
    int len = strlen(command);
    scroll = 0;
    if (e.key == KEY_ENTER || e.key == KEY_NUM_ENTER) {
        append("> ",INPUT);
        append(command,INPUT);
        terminal_output("\n");
        terminal_execute(command);
        if (scrollback[row].length) terminal_output("\n");
        klog("DEBUG","terminal command complete");
        age = -1;
        pos = 0;
        command[0] = 0;
    } else if (e.key == KEY_UP || e.key == KEY_DOWN) {
        /* Age -1 holds the unfinished line we left to browse history. */
        if (age < 0) strcpy(draft,command);
        int next = age + (e.key == KEY_UP ? 1 : -1);
        const char *s = next < 0 ? draft : terminal_history(next);
        if (s && next >= -1) {
            age = next;
            strcpy(command,s);
            pos = strlen(s);
        }
    } else if (e.key == KEY_LEFT && pos) --pos;
    else if (e.key == KEY_RIGHT && pos < len) ++pos;
    else if (e.key == KEY_HOME) pos = 0;
    else if (e.key == KEY_END) pos = len;
    else if (e.key == KEY_TAB) {
        const char *s = terminal_complete(command);
        if (s) {
            strcpy(command,s);
            pos = strlen(s);
        }
    } else if (e.key == KEY_BACKSPACE && pos) {
        --pos;
        memmove(command+pos,command+pos+1,len-pos);
    } else if (e.key == KEY_DELETE && pos < len) {
        memmove(command+pos,command+pos+1,len-pos);
    } else if (e.mods & MOD_CTRL) {
        if (e.key == KEY_L) terminal_system("clear","");
        else if ((e.mods & MOD_SHIFT) && e.key == KEY_C) {
            notify(clipboard_copy(command, len) ? "Command copied" : "No command to copy");
        } else if ((e.mods & MOD_SHIFT) && e.key == KEY_V) {
            const char *error = clipboard_paste_line(command, sizeof command, pos);
            if (error) notify(error);
            else pos += strlen(clipboard_text());
        } else if (e.key == KEY_C) { pos = 0; command[0] = 0; age = -1; }
    } else if (e.ascii >= ' ' && e.ascii <= '~' && len < TERMINAL_LINE_MAX) {
        memmove(command+pos+1,command+pos,len-pos+1);
        command[pos++] = e.ascii;
    }
}

static void header(struct rect b, bool can_scroll) {
    int x = b.x+20, right = b.x+b.w-20, y = b.y+14;
    line(x,b.y+40,right,b.y+40,BORDER);
    if (can_scroll) {
        char hint[32] = "PgUp   Scroll";
        if (scroll) format(hint,sizeof hint,"PgDn   %d row%s up",scroll,scroll == 1 ? "" : "s");
        right -= measure(SMALL,hint);
        text(right,y,SMALL,scroll ? accent : MUTED,hint);
        right -= 16;
    }
    const char *path = terminal_cwd();
    int width = measure(SMALL,path);
    if (width > right-x) {
        text(x,y,SMALL,MUTED,"...");
        x += measure(SMALL,"...");
        while (*path && width > right-x) {
            char ch[] = {*path++,0};
            width -= measure(SMALL,ch);
        }
    }
    text(x,y,SMALL,accent,path);
}

static void prompt(struct rect b, int y, int cells) {
    int x = b.x+20;
    round_box((struct rect){x-9,y-3,b.w-22,25},6,PANEL);
    text(x,y,MONO,accent,">");
    x += 2*CELL;
    cells -= 2;
    int start = pos >= cells ? pos-cells+1 : 0;
    struct rect old = clip_to((struct rect){x,y,cells*CELL,LEADING});
    text(x,y,MONO,INK,command+start);
    int caret = x+(pos-start)*CELL;
    if (command[pos]) fill((struct rect){caret,y+16,CELL,2},accent);
    else fill((struct rect){caret,y,2,18},accent);
    restore_clip(old);
}

static int rows(const struct entry *entry, int cols) {
    return entry->length ? (entry->length+cols-1)/cols : 1;
}

static void draw(struct rect b) {
    const uint32_t colors[] = {
        [INPUT]=accent, [OUTPUT]=INK, [RESULT]=0xafe4bf, [ERROR]=0xffbfb2, [HINT]=MUTED
    };
    int cols = (b.w-42)/CELL, y = b.y+b.h-37;
    int visible = (y-b.y-50)/LEADING;
    /* Count wrapped display rows, so Page Up can never hide all the text. */
    int total = 0;
    for (int i = 1; i <= available; i++)
        total += rows(&scrollback[(row+LINES-i)%LINES],cols);
    if (scroll > total-visible) scroll = total-visible;
    if (scroll < 0) scroll = 0;
    header(b,total > visible);
    prompt(b,y,cols);
    int skip = scroll;
    for (int i = 1; i <= available && visible > 0; ++i) {
        const struct entry *entry = &scrollback[(row+LINES-i)%LINES];
        for (int j = rows(entry,cols)-1; j >= 0 && visible > 0; j--) {
            if (skip) { --skip; continue; }
            char chunk[COLS+1];
            int len = entry->length-j*cols;
            if (len > cols) len = cols;
            memcpy(chunk,entry->data+j*cols,len);
            chunk[len] = 0;
            y -= LEADING;
            text(b.x+20,y,MONO,colors[entry->tone],chunk);
            --visible;
        }
    }
}

bool terminal_ui(struct ui_event e) {
    if (!started) {
        print(OUTPUT,"Yuti OS 0.1   /   Type help to list commands.");
        print(HINT,YUTI_CREDIT);
        print(HINT,"%s",home_message());
        if (home_writable())
            print(HINT,"Run snapshot to keep Home files across reboots.");
        terminal_output("\n");
        started = true;
    }
    if (e.action == KEY && e.key == KEY_PAGE_UP) scroll += 8;
    else if (e.action == KEY && e.key == KEY_PAGE_DOWN) scroll -= 8;
    else if (e.action == KEY) edit(e);
    else if (e.action == SCROLL) scroll += e.wheel*3;
    else if (e.action == DRAW) draw(e.area);
    return true;
}
