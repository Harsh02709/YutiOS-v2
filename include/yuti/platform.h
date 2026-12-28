#ifndef YUTI_PLATFORM_H
#define YUTI_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <yuti/linkage.h>

YUTI_BEGIN_DECLS
#define TICKS_PER_SECOND 100u

/* Single bootstrap CPU. Call once with interrupts disabled and logging available.
 * Returns with timer and available input IRQs enabled. */
void platform_init(void);
void user_self_test(void); /* trusted boot image, before worker scheduling */
/* Synchronous launch of the embedded ELF only. Result valid until next launch. */
const char *user_hello(void);
const char *user_duet(void); /* two private instances, preempted by IRQ0 */
const char *user_letters(const char *input, size_t length); /* folded byte stream */
const char *user_wc(const char *input, size_t length); /* one read-only snapshot */
/* Use PIT ticks for elapsed time. The RTC below is for calendar dates
 * and alarms, and can jump when the emulated wall clock is changed. */
uint64_t ticks(void);
uint64_t irq_count(unsigned irq); /* PIC line 0..15 */
void wait_ticks(uint64_t n);     /* requires interrupts enabled */
void platform_idle(void);         /* sleep until an interrupt unless input is ready */
YUTI_NORETURN void reboot(void);
YUTI_NORETURN void shutdown(void);

void cpu_brand(char name[49]); /* NUL-terminated CPUID model or vendor */
struct rtc_time {
    unsigned year, month, day, hour, minute, second;
};
bool rtc_read(struct rtc_time *out); /* QEMU CMOS wall clock, years 2000..2099 */

enum input_type { INPUT_KEY, INPUT_MOUSE };
enum key_modifier { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4, MOD_CAPS = 8 };
enum mouse_button { MOUSE_LEFT = 1, MOUSE_RIGHT = 2, MOUSE_MIDDLE = 4 };

/* Physical positions use translated set 1 make codes, bit 7 marks E0 keys.
 * Use ascii for layout-dependent text and key for non-text shortcuts. */
enum key_code {
    KEY_ESC = 0x01, KEY_BACKSPACE = 0x0e, KEY_TAB, KEY_Q, KEY_W, KEY_E, KEY_R,
    KEY_T, KEY_Y, KEY_U, KEY_I, KEY_O, KEY_P, KEY_ENTER = 0x1c, KEY_LCTRL,
    KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K, KEY_L,
    KEY_LSHIFT = 0x2a, KEY_Z = 0x2c, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M,
    KEY_RSHIFT = 0x36, KEY_LALT = 0x38, KEY_SPACE, KEY_CAPS,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
    KEY_F10, KEY_F11 = 0x57, KEY_F12, KEY_NUM_ENTER = 0x9c, KEY_RCTRL,
    KEY_RALT = 0xb8, KEY_HOME = 0xc7, KEY_UP, KEY_PAGE_UP, KEY_LEFT = 0xcb,
    KEY_RIGHT = 0xcd, KEY_END = 0xcf, KEY_DOWN, KEY_PAGE_DOWN, KEY_INSERT, KEY_DELETE
};

struct input_event {
    enum input_type type;
    unsigned mods;
    enum key_code key;
    char ascii;              /* US layout, Enter = '\n', zero for non-text keys */
    bool pressed, repeat;    /* key make/break and hardware typematic */
    int dx, dy, wheel;       /* relative screen motion, positive right/down */
    unsigned buttons;        /* current state, including releases */
};

/* Poll from the main loop. On overflow retain the newest events. */
bool input_poll(struct input_event *out);
uint64_t input_dropped(void);
YUTI_END_DECLS

#endif
