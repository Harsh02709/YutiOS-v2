#include "../../drivers/input/decode.h"
#include <assert.h>
#include <stdio.h>

static struct input_event take(struct input_state *s) {
    struct input_event e;
    assert(input_take(s, &e));
    return e;
}

static struct input_event key(struct input_state *s, uint8_t byte) {
    input_key_byte(s, byte);
    struct input_event e = take(s);
    assert(e.type == INPUT_KEY);
    return e;
}

static void test_keyboard(void) {
    struct input_state s = {0};
    /* In scan code set 1 the A key sends 0x1e on press and 0x9e on
     * release. A second 0x1e before release is a repeat. */
    struct input_event e = key(&s, 0x1e);
    assert(e.pressed && e.key == KEY_A && e.ascii == 'a' && !e.repeat);
    assert(key(&s, 0x1e).repeat);
    assert(!key(&s, 0x9e).pressed);
    assert(!key(&s, 0x1e).repeat);
    assert(key(&s, 0x2a).mods == MOD_SHIFT);
    assert(key(&s, 0x36).mods == MOD_SHIFT);
    assert(key(&s, 0xaa).mods == MOD_SHIFT);
    assert(key(&s, 0x1e).ascii == 'A');
    assert(key(&s, 0x02).ascii == '!');
    assert(key(&s, 0x3a).mods == (MOD_CAPS | MOD_SHIFT));
    assert(key(&s, 0x3a).repeat);
    assert(key(&s, 0xba).mods == (MOD_CAPS | MOD_SHIFT));
    assert(key(&s, 0x1e).ascii == 'a');
    assert(key(&s, 0xb6).mods == MOD_CAPS);
    assert(key(&s, 0x1e).ascii == 'A');
    assert(key(&s, 0x02).ascii == '1');
    assert(key(&s, 0x3a).mods == 0);
    assert(key(&s, 0x1d).mods == MOD_CTRL);
    input_key_byte(&s, 0xe0);
    assert(key(&s, 0x38).mods == (MOD_ALT | MOD_CTRL));
    input_key_byte(&s, 0xe0);
    assert(key(&s, 0xb8).mods == MOD_CTRL);
    assert(key(&s, 0x9d).mods == 0);
    assert(key(&s, 0x0e).ascii == '\b');
    assert(key(&s, 0x0f).ascii == '\t');
    assert(key(&s, 0x1c).ascii == '\n');
    assert(key(&s, 0x39).ascii == ' ');
    assert(key(&s, 0x01).ascii == 27);
    assert(key(&s, 0x3b).key == KEY_F1);
    assert(key(&s, 0x58).key == KEY_F12);
    input_key_byte(&s, 0xe0);
    e = key(&s, 0x4b);
    assert(e.key == KEY_LEFT && !e.ascii && e.pressed);
    input_key_byte(&s, 0xe0);
    e = key(&s, 0xcb);
    assert(e.key == KEY_LEFT && !e.pressed);

    const uint8_t pause[] = {0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5};
    for (unsigned i = 0; i < sizeof pause; ++i)
        input_key_byte(&s, pause[i]);
    assert(s.count == 0);
    assert(key(&s, 0x2e).mods == 0);
}

static void test_mouse(void) {
    struct input_state s = {0};
    input_mouse_byte(&s, 0x03); /* unsynchronized */
    input_mouse_byte(&s, 0x29); /* left button, positive x, negative y */
    input_mouse_byte(&s, 200);
    assert(s.count == 0);
    assert(key(&s, 0x2a).mods == MOD_SHIFT);
    input_mouse_byte(&s, 254);
    struct input_event e = take(&s);
    assert(e.type == INPUT_MOUSE && e.dx == 200 && e.dy == 2);
    assert(e.buttons == MOUSE_LEFT && e.mods == MOD_SHIFT && !e.wheel);
    input_mouse_byte(&s, 0x18);
    input_mouse_byte(&s, 0);
    input_mouse_byte(&s, 120);
    e = take(&s);
    assert(!e.buttons && e.dx == -256 && e.dy == -120);
    s.wheel_enabled = true;
    input_mouse_byte(&s, 0xce);
    input_mouse_byte(&s, 0);
    input_mouse_byte(&s, 0);
    assert(s.count == 0);
    input_mouse_byte(&s, 0xff);
    e = take(&s);
    assert(e.dx == 255 && e.dy == -255 && e.wheel == -1);
    assert(e.buttons == (MOUSE_MIDDLE | MOUSE_RIGHT));
}

static void test_overflow(void) {
    struct input_state s = {0};
    for (unsigned i = 0; i < INPUT_CAPACITY + 5; ++i)
        input_key_byte(&s, (uint8_t)(2 + i % 10));
    assert(s.count == INPUT_CAPACITY && s.dropped == 5);
    for (unsigned i = 0; i < INPUT_CAPACITY; ++i)
        assert(take(&s).key == 2 + (i + 5) % 10);
    struct input_event e;
    assert(!input_take(&s, &e));
    assert(key(&s, 0x1c).ascii == '\n');
}

static void mouse(struct input_state *s, unsigned buttons) {
    input_mouse_byte(s, 8 | buttons);
    input_mouse_byte(s, 3);
    input_mouse_byte(s, 4);
    if (s->wheel_enabled) input_mouse_byte(s, 1);
}

static void test_capture_overflow(void) {
    struct input_state s = {.wheel_enabled = true};
    struct input_event e;
    mouse(&s, MOUSE_LEFT);
    assert(take(&s).buttons == MOUSE_LEFT);
    assert(key(&s, KEY_LSHIFT).mods == MOD_SHIFT);

    /* Lose the release and the Shift break while a drag is captured.
     * Repair the button before any retained key, even with a wrapped queue. */
    mouse(&s, 0);
    input_key_byte(&s, KEY_LSHIFT | 0x80);
    for (unsigned i = 0; i < 2 * INPUT_CAPACITY; ++i)
        input_key_byte(&s, 2 + i % 10);
    assert(s.count == INPUT_CAPACITY && s.dropped == INPUT_CAPACITY + 2);
    e = take(&s);
    assert(e.type == INPUT_MOUSE && !e.buttons && e.mods == MOD_SHIFT);
    assert(!e.dx && !e.dy && !e.wheel);
    for (unsigned i = 0; i < INPUT_CAPACITY; ++i) {
        e = take(&s);
        assert(e.type == INPUT_KEY && e.key == 2 + (INPUT_CAPACITY + i) % 10 && !e.mods);
    }
    assert(!input_take(&s, &e));

    /* A lost press followed by retained drag packets must not click
     * anything. Release re-enables that button independently. */
    mouse(&s, MOUSE_LEFT);
    mouse(&s, MOUSE_LEFT);
    mouse(&s, MOUSE_LEFT | MOUSE_RIGHT);
    mouse(&s, MOUSE_RIGHT);
    mouse(&s, MOUSE_LEFT | MOUSE_RIGHT);
    for (unsigned i = 4; i < INPUT_CAPACITY; ++i) input_key_byte(&s, KEY_A);
    e = take(&s);
    assert(e.type == INPUT_MOUSE && !e.buttons && e.dx == 3 && e.dy == -4 && e.wheel == 1);
    assert(take(&s).buttons == MOUSE_RIGHT);
    assert(take(&s).buttons == MOUSE_RIGHT);
    assert(take(&s).buttons == (MOUSE_LEFT | MOUSE_RIGHT));
    while (input_take(&s, &e)) assert(e.type == INPUT_KEY);

    /* A release and a later press both lost must end the old capture,
     * while a button held throughout remains down. */
    mouse(&s, MOUSE_RIGHT);
    mouse(&s, MOUSE_LEFT | MOUSE_RIGHT);
    mouse(&s, MOUSE_LEFT | MOUSE_RIGHT);
    mouse(&s, 0);
    mouse(&s, MOUSE_LEFT);
    for (unsigned i = 3; i < INPUT_CAPACITY; ++i) input_key_byte(&s, KEY_B);
    e = take(&s);
    assert(e.type == INPUT_MOUSE && e.buttons == MOUSE_RIGHT && !e.dx && !e.wheel);
    e = take(&s);
    assert(e.type == INPUT_MOUSE && e.buttons == MOUSE_RIGHT && e.dx == 3);
    assert(!take(&s).buttons);
    assert(take(&s).buttons == MOUSE_LEFT);
}

static void test_switch_overflow(void) {
    struct input_state s = {0};
    assert(key(&s, KEY_LALT).mods == MOD_ALT);
    assert(key(&s, KEY_TAB).mods == MOD_ALT);
    input_key_byte(&s, 0xe0);
    assert(key(&s, KEY_LALT).key == KEY_RALT);
    input_key_byte(&s, KEY_LALT | 0x80);  /* right Alt still held */
    input_key_byte(&s, 0xe0);
    input_key_byte(&s, KEY_LALT | 0x80);
    for (unsigned i = 0; i < INPUT_CAPACITY; ++i) input_key_byte(&s, KEY_A);
    struct input_event e = take(&s);
    assert(e.type == INPUT_KEY && e.key == KEY_RALT && !e.pressed && !e.mods);
    assert(take(&s).key == KEY_A && s.dropped == 2);
}

int main(void) {
    test_keyboard();
    test_mouse();
    test_overflow();
    test_capture_overflow();
    test_switch_overflow();
    puts("PASS input: set 1 keyboard, PS/2 packets, overflow and capture recovery");
    return 0;
}
