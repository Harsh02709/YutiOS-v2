#include <string.h>
#include <yuti/calc.h>
#include <yuti/clipboard.h>
#include <yuti/log.h>
#include <yuti/ui.h>

enum mode { BASIC, SCIENTIFIC, PROGRAMMER };
enum { ROWS = 6, HISTORY = 6 };
static const char *const tabs[] = { "Standard", "Scientific", "Programmer", "History" };
static const char *const memory_keys[] = { "MC", "MR", "M-", "M+" };
static const char *const basic[ROWS][4] = {
    { "AC", "CE", "%", "Del" },
    { "(", ")", "+/-", "/" },
    { "7", "8", "9", "*" },
    { "4", "5", "6", "-" },
    { "1", "2", "3", "+" },
    { "0", ".", "Ans", "=" },
};
static const char *const science[ROWS][3] = {
    { "sin", "cos", "tan" },
    { "asin", "acos", "atan" },
    { "ln", "log", "exp" },
    { "sqrt", "cbrt", "^" },
    { "pi", "e", "!" },
    { "abs", "Rad", "Deg" },
};
static const char *const programmer[ROWS][6] = {
    { "0x", "0b", "0o", "AC", "CE", "Del" },
    { "A", "B", "C", "(", ")", "~" },
    { "D", "E", "F", "&", "|", "xor" },
    { "7", "8", "9", "<<", ">>", "/" },
    { "4", "5", "6", "+", "-", "*" },
    { "1", "2", "3", "0", "Ans", "=" },
};

struct calculation {
    char expr[256], value[64];
    enum mode mode;
    unsigned bits;
    bool degrees;
};

/* One calculator window per desktop. History and memory live until reboot. */
static struct {
    enum mode mode;
    bool result, history, degrees;
    char input[256], error[64], memory[64];
    struct calculation log[HISTORY];
    unsigned count, bits;
} calc = { .bits = 32 };

static unsigned width_bits(void) {
    return calc.mode == PROGRAMMER ? calc.bits : 32;
}

static const char *width_name(unsigned bits) {
    return bits == 8 ? "8 bit" : bits == 16 ? "16 bit" : "32 bit";
}

static void set_width(unsigned bits) {
    if (calc.bits == bits) return;
    calc.bits = bits;
    *calc.error = 0;
    /* Re-evaluate the original expression, keeping the old result in History. */
    if (calc.result && calc.count && calc.log[0].mode == PROGRAMMER) {
        strcpy(calc.input, calc.log[0].expr);
        calc.result = false;
    }
}

static bool is_operator(char c) {
    return c && strchr("+-*/^&|<>~(", c);
}

/* Find the last entry for CE and sign changes, including a function call,
 * postfix operators and an optional unary minus, without evaluating it. */
static size_t entry_start(void) {
    const char *s = calc.input;
    size_t i = strlen(s);
    while (i && strchr(" !%", s[i - 1]))
        --i;
    if (i && s[i - 1] == ')') {
        unsigned depth = 1;
        --i;
        while (i && depth) {
            --i;
            if (s[i] == ')')
                ++depth;
            if (s[i] == '(')
                --depth;
        }
    }
    while (i && strchr("0123456789.abcdefghijklmnopqrstuvwxyzABCDEF", s[i - 1]))
        --i;
    if (i && s[i - 1] == '-' && (i == 1 || is_operator(s[i - 2])))
        --i;
    return i;
}

static void append(const char *key) {
    if (calc.result) {
        if (!strchr("+-*/^%!&|<>", *key) && strcmp(key, " xor "))
            *calc.input = 0;
        else if (*calc.input == '-' && strchr("^!%", *key)) {
            /* Keep the sign attached to the displayed operand. */
            char grouped[68];
            format(grouped, sizeof grouped, "(%s)", calc.input);
            strcpy(calc.input, grouped);
        }
        calc.result = false;
    }
    size_t n = strlen(calc.input);
    if (n + strlen(key) < sizeof calc.input)
        strcpy(calc.input + n, key);
    else
        strcpy(calc.error, "Expression too long");
}

static void recall(const char *value) {
    size_t n = strlen(calc.input);
    if (calc.result || (n && !is_operator(calc.input[n - 1]) && calc.input[n - 1] != ' '))
        *calc.input = 0;
    calc.result = false;
    if (*value == '-' && *calc.input) {
        char grouped[68];
        format(grouped, sizeof grouped, "(%s)", value);
        append(grouped);
    } else {
        append(value);
    }
}

static void calculate(const char *key) {
    char value[64];
    if (!calc_eval_width(*calc.input ? calc.input : "0", calc.degrees, width_bits(), value, NULL)) {
        strcpy(calc.error, value);
        return;
    }
    if (*key == 'M') {
        char expression[136], result[64];
        format(expression, sizeof expression, "%s%c(%s)",
               *calc.memory ? calc.memory : "0", key[1], value);
        if (calc_eval(expression, result))
            strcpy(calc.memory, result);
        else
            strcpy(calc.error, result);
        return;
    }
    if (calc.result || !*calc.input)
        return;
    if (calc.count < HISTORY)
        ++calc.count;
    memmove(calc.log + 1, calc.log, (calc.count - 1) * sizeof calc.log[0]);
    calc.log[0].mode = calc.mode;
    calc.log[0].bits = width_bits();
    calc.log[0].degrees = calc.degrees;
    strcpy(calc.log[0].expr, calc.input);
    strcpy(calc.log[0].value, value);
    strcpy(calc.input, value);
    calc.result = true;
}

static bool uses_angle(const char *expr) {
    return strstr(expr, "sin") || strstr(expr, "cos") || strstr(expr, "tan");
}

static void set_angle(bool degrees) {
    if (calc.degrees == degrees) return;
    /* Reopen a displayed trig expression for a new preview. The original
     * evaluation and its unit remain available in History. */
    if (calc.result && calc.count && uses_angle(calc.log[0].expr)) {
        strcpy(calc.input, calc.log[0].expr);
        calc.result = false;
    }
    calc.degrees = degrees;
    *calc.error = 0;
}

static bool function_key(const char *key) {
    static const char *const names[] = {
        "sin", "cos", "tan", "asin", "acos", "atan",
        "ln", "log", "exp", "sqrt", "cbrt", "abs"
    };
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i)
        if (!strcmp(key, names[i])) return true;
    return false;
}

static void press(const char *key) {
    *calc.error = 0;
    calc.history = false;
    if (!strcmp(key, "AC")) {
        *calc.input = 0;
        calc.result = false;
    } else if (!strcmp(key, "Del") || !strcmp(key, "CE")) {
        size_t n = strlen(calc.input);
        if (n)
            calc.input[*key == 'D' ? n - 1 : entry_start()] = 0;
        calc.result = false;
    } else if (!strcmp(key, "+/-")) {
        char *start = calc.input + entry_start();
        if (*start == '-')
            memmove(start, start + 1, strlen(start));
        else if (strlen(calc.input) + 1 < sizeof calc.input) {
            memmove(start + 1, start, strlen(start) + 1);
            *start = '-';
        } else {
            strcpy(calc.error, "Expression too long");
        }
        calc.result = false;
    } else if (!strcmp(key, "MC")) {
        *calc.memory = 0;
    } else if (!strcmp(key, "MR")) {
        recall(*calc.memory ? calc.memory : "0");
    } else if (!strcmp(key, "Ans")) {
        recall(calc.count ? calc.log[0].value : "0");
    } else if (!strcmp(key, "M+") || !strcmp(key, "M-") || !strcmp(key, "=")) {
        calculate(key);
    } else if (!strcmp(key, "Rad") || !strcmp(key, "Deg")) {
        set_angle(*key == 'D');
    } else if (function_key(key)) {
        if (calc.result) {
            /* A finished decimal result occupies fewer than 64 bytes. */
            char expression[72];
            format(expression, sizeof expression, "%s(%s)", key, calc.input);
            strcpy(calc.input, expression);
            calc.result = false;
        } else {
            char prefix[8];
            format(prefix, sizeof prefix, "%s(", key);
            append(prefix);
        }
    } else {
        append(!strcmp(key, "xor") ? " xor " : key);
    }
}

static bool can_copy(void) {
    return calc.result && !*calc.error;
}

static void copy_result(void) {
    if (can_copy() && clipboard_copy(calc.input, strlen(calc.input)))
        notify("Result copied");
    else
        notify("Press = for a result to copy");
}

static void keyboard(struct ui_event e) {
    if (e.key == KEY_C && (e.mods & MOD_CTRL)) {
        copy_result();
    } else if (e.key == KEY_D && (e.mods & MOD_CTRL)) {
        if (!e.repeat) set_angle(!calc.degrees);
    } else if (e.key == KEY_W && (e.mods & MOD_CTRL) && calc.mode == PROGRAMMER && !calc.history) {
        if (!e.repeat) set_width(calc.bits == 32 ? 8 : calc.bits * 2);
    } else if (e.key == KEY_TAB) {
        calc.mode = (calc.mode + 1) % 3;
        calc.history = false;
    } else if (e.key == KEY_ESC && calc.history) {
        calc.history = false;
    } else if (e.key == KEY_ESC) {
        press("AC");
    } else if (e.key == KEY_DELETE) {
        press("CE");
    } else if (e.key == KEY_BACKSPACE || e.ascii == '\b') {
        press("Del");
    } else if (e.ascii == '\n' || e.ascii == '=') {
        press("=");
    } else if (e.ascii >= 32 && e.ascii <= 126 && !(e.mods & (MOD_CTRL | MOD_ALT))) {
        press((char[]){e.ascii, 0});
    }
}

static struct rect cell(struct rect area, int col, int cols, int row, int rows, int gap) {
    int x = col * (area.w + gap) / cols;
    int y = row * (area.h + gap) / rows;
    return (struct rect){area.x + x, area.y + y,
        (col + 1) * (area.w + gap) / cols - gap - x,
        (row + 1) * (area.h + gap) / rows - gap - y};
}

static void aligned(struct rect box, enum font font, uint32_t color, const char *s) {
    struct rect previous = clip_to(box);
    text(box.x + box.w - measure(font, s), box.y, font, color, s);
    restore_clip(previous);
}

static void display(struct rect area, const char *preview) {
    const char *shown = *calc.input ? calc.input : "0";
    char note[72] = "";
    if (!calc.result && *calc.input && preview && strcmp(preview, calc.input))
        format(note, sizeof note, "= %s", preview);
    bool failed = *calc.error;
    const char *small = failed ? shown : calc.result && calc.count ? calc.log[0].expr : note;
    int indent = 0;
    if (calc.mode == SCIENTIFIC || uses_angle(shown) || uses_angle(small)) {
        text(area.x, area.y+1, SMALL, accent, calc.degrees ? "DEG" : "RAD");
        indent = 42;
    }
    aligned((struct rect){area.x+indent, area.y, area.w-indent, 19}, BODY, MUTED, small);
    if (failed)
        shown = calc.error;
    enum font face = measure(LARGE, shown) <= area.w ? LARGE : BOLD;
    aligned((struct rect){area.x, area.y + (face == LARGE ? 22 : 30), area.w, 32},
            face, failed ? DANGER : INK, shown);
}

static void keycap(struct rect box, const char *key) {
    if (!strcmp(key, "=")) {
        button(box, key, true);
        return;
    }
    if (!strcmp(key, "Rad") || !strcmp(key, "Deg")) {
        bool active = calc.degrees == (*key == 'D');
        round_box(box, 6, active ? RAISED : hovered(box) ? BORDER : PANEL);
        label(box, SMALL, active ? accent : MUTED, key);
        if (active) fill((struct rect){box.x+9,box.y+box.h-4,box.w-18,2},accent);
        return;
    }
    bool digit = *key >= '0' && *key <= '9' && !key[1];
    bool op = !key[1] && strchr("+-*/^%!", *key);
    bool hover = hovered(box);
    round_box(box, 6, digit ? (hover ? BORDER : RAISED) : (hover ? RAISED : PANEL));
    if (!strcmp(key, "*") || !strcmp(key, "/")) {
        int x = box.x + box.w / 2, y = box.y + box.h / 2;
        if (*key == '*') {
            line(x - 4, y - 4, x + 4, y + 4, accent);
            line(x - 4, y + 4, x + 4, y - 4, accent);
        } else {
            line(x - 6, y, x + 6, y, accent);
            circle(x, y - 5, 1, accent);
            circle(x, y + 5, 1, accent);
        }
    } else {
        label(box, digit || op ? LARGE : BOLD, op ? accent : digit ? INK : MUTED, key);
    }
}

static void history(struct ui_event e, struct rect keys, struct rect bar) {
    if (e.action == DRAW) {
        if (!calc.count) {
            label(keys, BODY, MUTED, "No calculations yet");
            return;
        }
        text(bar.x + 4, bar.y + 6, SMALL, MUTED, "Select a calculation to edit");
        label((struct rect){bar.x + bar.w - 72, bar.y, 72, bar.h}, BOLD, accent, "Clear");
    } else if (inside((struct rect){bar.x + bar.w - 72, bar.y, 72, bar.h}, e.x, e.y)) {
        calc.count = 0;
        return;
    }
    for (unsigned i = 0; i < calc.count; ++i) {
        struct rect row = cell(keys, 0, 1, (int)i, HISTORY, 3);
        if (e.action == CLICK && inside(row, e.x, e.y)) {
            calc.mode = calc.log[i].mode;
            if (calc.mode == PROGRAMMER) calc.bits = calc.log[i].bits;
            calc.degrees = calc.log[i].degrees;
            strcpy(calc.input, calc.log[i].expr);
            calc.result = calc.history = false;
            *calc.error = 0;
            return;
        }
        if (e.action == DRAW) {
            round_box(row, 5, hovered(row) ? RAISED : PANEL);
            int split = row.x + row.w - 12 - measure(BOLD, calc.log[i].value);
            int x = row.x + 10, y = row.y + (row.h - 15) / 2;
            if (calc.log[i].mode == PROGRAMMER) {
                text(x, y+1, SMALL, accent, width_name(calc.log[i].bits));
                x += 48;
            }
            if (uses_angle(calc.log[i].expr)) {
                text(x, y+1, SMALL, accent, calc.log[i].degrees ? "DEG" : "RAD");
                x += 42;
            }
            struct rect old = clip_to((struct rect){x, row.y, split - x - 12, row.h});
            text(x, y, BODY, MUTED, calc.log[i].expr);
            restore_clip(old);
            text(split, y, BOLD, INK, calc.log[i].value);
        }
    }
}

static void radix(struct ui_event e, struct rect box, const char *name,
                  const char *prefix, const char *digits) {
    if (e.action == DRAW) {
        round_box(box, 4, hovered(box) ? RAISED : PANEL);
        text(box.x+7, box.y+5, SMALL, accent, name);
        aligned((struct rect){box.x+39,box.y+4,box.w-46,18}, MONO, INK, digits);
    } else if (inside(box,e.x,e.y)) {
        char literal[35];
        format(literal,sizeof literal,"%s%s",prefix,digits);
        if (clipboard_copy(literal,strlen(literal))) notify("Number copied with base prefix");
    }
}

static void conversions(struct ui_event e, struct rect bar, const struct calc_forms *forms) {
    struct rect widths = {bar.x+180, bar.y, bar.w-180, bar.h};
    for (int i = 0; i < 3; ++i) {
        unsigned bits = 8u << i;
        struct rect box = cell(widths, i, 3, 0, 1, 3);
        if (e.action == CLICK && inside(box,e.x,e.y)) {
            set_width(bits);
            return;
        }
        if (e.action != DRAW) continue;
        bool active = bits == calc.bits;
        round_box(box, 5, active ? RAISED : hovered(box) ? BORDER : PANEL);
        label(box, SMALL, active ? accent : MUTED, width_name(bits));
    }
    struct rect strip = {bar.x, bar.y+33, bar.w, 50};
    if (!*forms->bin) {
        if (e.action == DRAW)
            label(strip, SMALL, MUTED, "Enter an unsigned integer within the selected width");
        return;
    }
    radix(e,cell(strip,0,2,0,2,4),"HEX","0x",forms->hex);
    radix(e,cell(strip,1,2,0,2,4),"OCT","0o",forms->oct);
    radix(e,cell(strip,0,1,1,2,4),"BIN","0b",forms->bin);
}

bool calculator_ui(struct ui_event e) {
    if (e.action == KEY)
        keyboard(e);
    if (e.action != DRAW && e.action != CLICK)
        return true;

    int x = e.area.x + 12, y = e.area.y, width = e.area.w - 24;
    struct rect modes = {x, y + 4, width, 31};
    struct rect bar = {x, y + 104, width, 28};
    struct rect keys = {x, y + 140, width, e.area.h - 152};
    for (int i = 0; i < 4; ++i) {
        struct rect tab = cell(modes, i, 4, 0, 1, 0);
        if (e.action == CLICK && inside(tab, e.x, e.y)) {
            calc.history = i == 3;
            if (!calc.history)
                calc.mode = i;
            return true;
        }
        if (e.action == DRAW) {
            bool selected = i == (calc.history ? 3 : (int)calc.mode);
            label(tab, SMALL, selected ? accent : hovered(tab) ? INK : MUTED, tabs[i]);
            fill((struct rect){tab.x, tab.y + tab.h - 2, tab.w, selected ? 2 : 1},
                 selected ? accent : BORDER);
        }
    }
    struct rect screen = {x + 5, y + 42, width - 10, 56};
    if (can_copy()) {
        struct rect copy = {screen.x, screen.y + 22, 64, 30};
        if (e.action == CLICK && inside(copy, e.x, e.y)) {
            copy_result();
            return true;
        }
        if (e.action == DRAW)
            button(copy, "Copy", false);
        screen.x += copy.w + 8;
        screen.w -= copy.w + 8;
    }
    bool words = calc.mode == PROGRAMMER && !calc.history;
    struct calc_forms forms;
    char preview[64];
    /* A redraw can evaluate the same input many times. Keep its preview
     * local so only an explicit calculation enters the history. */
    bool valid = calc_eval_width(*calc.input ? calc.input : "0", calc.degrees,
                                 width_bits(), preview, words ? &forms : NULL);
    if (e.action == DRAW)
        display(screen, valid ? preview : NULL);

    if (calc.history) {
        history(e, keys, bar);
        return true;
    }
    for (int i = 0; i < 4; ++i) {
        struct rect box = cell((struct rect){bar.x, bar.y, 176, bar.h}, i, 4, 0, 1, 2);
        if (e.action == DRAW) {
            if (hovered(box))
                round_box(box, 5, PANEL);
            label(box, SMALL, MUTED, memory_keys[i]);
        } else if (inside(box, e.x, e.y)) {
            press(memory_keys[i]);
            return true;
        }
    }
    if (words) {
        conversions(e, bar, &forms);
        keys.y += 54;
        keys.h -= 54;
    } else if (e.action == DRAW && *calc.memory) {
        char value[68];
        format(value, sizeof value, "M  %s", calc.memory);
        aligned((struct rect){x + 180, bar.y + 6, width - 184, 20}, SMALL, accent, value);
    }
    int cols = calc.mode == PROGRAMMER ? 6 : calc.mode == SCIENTIFIC ? 7 : 4;
    for (int row = 0; row < ROWS; ++row) {
        for (int col = 0; col < cols; ++col) {
            struct rect box = cell(keys, col, cols, row, ROWS, 5);
            const char *key = calc.mode == PROGRAMMER ? programmer[row][col]
                            : calc.mode == SCIENTIFIC && col < 3 ? science[row][col]
                            : basic[row][col - (calc.mode == SCIENTIFIC ? 3 : 0)];
            if (e.action == DRAW)
                keycap(box, key);
            else if (inside(box, e.x, e.y)) {
                press(key);
                return true;
            }
        }
    }
    return true;
}
