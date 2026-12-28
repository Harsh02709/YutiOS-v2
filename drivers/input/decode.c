#include "decode.h"

static void enqueue(struct input_state *s, struct input_event e) {
    if (s->count == INPUT_CAPACITY) {
        const struct input_event *old = &s->queue[s->head];
        if (old->type == INPUT_MOUSE) {
            /* Only release buttons the reader has seen. If a press was
             * evicted, suppress its drag packets until that button goes up. */
            if (s->buttons & ~old->buttons) {
                s->buttons &= old->buttons;
                s->release_pending = true;
                s->release_mods = old->mods;
            }
            s->suppressed = old->buttons & ~s->buttons;
        } else if (!old->pressed && !(old->mods & MOD_ALT) &&
                   (old->key == KEY_LALT || old->key == KEY_RALT)) {
            /* The window switcher accepts on the last Alt release. */
            s->alt_release = *old;
        }
        s->head = (s->head + 1) % INPUT_CAPACITY;
        --s->count;
        ++s->dropped;
    }
    s->queue[(s->head + s->count) % INPUT_CAPACITY] = e;
    ++s->count;
}

bool input_take(struct input_state *s, struct input_event *out) {
    /* Overflow leaves the ring full. Deliver one coalesced release before
     * the surviving events, without replaying discarded motion or scroll. */
    if (s->release_pending) {
        s->release_pending = false;
        *out = (struct input_event){.type = INPUT_MOUSE, .buttons = s->buttons,
                                    .mods = s->release_mods};
        return true;
    }
    if (s->alt_release.key) {
        *out = s->alt_release;
        s->alt_release.key = 0;
        return true;
    }
    if (!s->count)
        return false;
    *out = s->queue[s->head];
    if (out->type == INPUT_MOUSE) {
        s->suppressed &= out->buttons;
        out->buttons &= ~s->suppressed;
        s->buttons = out->buttons;
    }
    s->head = (s->head + 1) % INPUT_CAPACITY;
    --s->count;
    return true;
}

static unsigned modifiers(const struct input_state *s) {
    return ((s->down[KEY_LSHIFT] || s->down[KEY_RSHIFT]) ? MOD_SHIFT : 0)
         | ((s->down[KEY_LCTRL] || s->down[KEY_RCTRL]) ? MOD_CTRL : 0)
         | ((s->down[KEY_LALT] || s->down[KEY_RALT]) ? MOD_ALT : 0)
         | (s->caps ? MOD_CAPS : 0);
}

static char translate(uint8_t code, unsigned mods) {
    static const char normal[] =
        "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\x60"
        "\0\\zxcvbnm,./\0*\0 ";
    static const char shifted[] =
        "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~"
        "\0|ZXCVBNM<>?\0*\0 ";
    _Static_assert(sizeof normal == KEY_SPACE + 2, "incorrect scan code table");
    _Static_assert(sizeof shifted == sizeof normal, "incorrect shift table");
    if (code == KEY_NUM_ENTER)
        return '\n';
    if (code == 0xb5)
        return '/'; /* keypad slash */
    if (code > KEY_SPACE)
        return 0;
    bool upper = (mods & MOD_SHIFT) != 0;
    if ((mods & MOD_CAPS) && normal[code] >= 'a' && normal[code] <= 'z')
        upper = !upper;
    return upper ? shifted[code] : normal[code];
}

void input_key_byte(struct input_state *s, uint8_t byte) {
    if (s->pause_left) {
        --s->pause_left;
        return;
    }
    if (byte == 0xe1) {
        /* Pause has no ordinary break code. Consume its embedded Ctrl codes. */
        s->pause_left = 5;
        s->extended = false;
        return;
    }
    if (byte == 0xe0) {
        s->extended = true;
        return;
    }

    /* Bit 7 of the incoming set 1 byte means release. In our key table
     * the same bit distinguishes an E0-prefixed key, so press and
     * release find the same slot even for keys like right Ctrl. */
    uint8_t code = (byte & 0x7f) | (s->extended ? 0x80 : 0);
    s->extended = false;
    if (code == 0xaa || code == 0xb6 || !byte || byte == 0xff)
        return; /* Print Screen's synthetic shifts, and overrun bytes */

    bool pressed = !(byte & 0x80);
    bool repeat = pressed && s->down[code];
    s->down[code] = pressed;
    if (code == KEY_CAPS && pressed && !repeat)
        s->caps = !s->caps;
    unsigned mods = modifiers(s);
    enqueue(s, (struct input_event){
        .type = INPUT_KEY, .key = code, .ascii = translate(code, mods),
        .pressed = pressed, .repeat = repeat, .mods = mods
    });
}

static int movement(uint8_t value, bool negative, bool overflow) {
    /* The sign is a ninth bit, independent of the high bit of value. */
    if (overflow)
        return negative ? -255 : 255;
    return (int)value - (negative ? 256 : 0);
}

void input_mouse_byte(struct input_state *s, uint8_t byte) {
    if (!s->packet_used && !(byte & 8))
        return; /* bit 3 is always set on packet boundaries */
    s->packet[s->packet_used++] = byte;
    if (s->packet_used < (s->wheel_enabled ? 4u : 3u))
        return;
    s->packet_used = 0;

    uint8_t flags = s->packet[0];
    enqueue(s, (struct input_event){
        .type = INPUT_MOUSE, .buttons = flags & 7, .mods = modifiers(s),
        .dx = movement(s->packet[1], flags & 0x10, flags & 0x40),
        /* PS/2 reports positive Y upward. Screen rows increase downward. */
        .dy = -movement(s->packet[2], flags & 0x20, flags & 0x80),
        .wheel = s->wheel_enabled ? (int8_t)s->packet[3] : 0
    });
}
