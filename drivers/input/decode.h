#ifndef YUTI_INPUT_DECODE_H
#define YUTI_INPUT_DECODE_H

#include <yuti/platform.h>

/* The ring and decoder state are owned by the IRQ handler. Readers mask
 * interrupts on the same CPU for the duration of a dequeue. */
#define INPUT_CAPACITY 128u
struct input_state {
    /* Decoder state spans interrupts. A prefix or partial mouse packet
     * may arrive in a different interrupt from the byte that completes it. */
    bool down[256];
    bool extended, caps;
    unsigned pause_left;
    uint8_t packet[4];
    unsigned packet_used;
    bool wheel_enabled;
    /* Button state at the ring head, plus presses lost to overflow. */
    unsigned buttons, suppressed;
    bool release_pending;
    unsigned release_mods;
    struct input_event alt_release; /* final Alt break lost during switching */
    struct input_event queue[INPUT_CAPACITY];
    unsigned head, count;
    uint64_t dropped;
};

void input_key_byte(struct input_state *s, uint8_t byte);
void input_mouse_byte(struct input_state *s, uint8_t byte);
bool input_take(struct input_state *s, struct input_event *out);

#endif
