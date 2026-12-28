#include "ps2.h"
#include "decode.h"
#include "../../arch/x86_64/io.h"
#include <yuti/log.h>

enum {
    DATA = 0x60, CONTROL = 0x64, READABLE = 1, BUSY = 2, AUX = 0x20,
    GET_CONFIG = 0x20, SET_CONFIG = 0x60, WRITE_MOUSE = 0xd4,
    ENABLE_KBD = 0xae, DISABLE_KBD = 0xad, ENABLE_AUX = 0xa8, DISABLE_AUX = 0xa7,
    KBD_IRQ = 1, AUX_IRQ = 2, KBD_OFF = 0x10, AUX_OFF = 0x20, TRANSLATE = 0x40,
    ACK = 0xfa, RESEND = 0xfe, DEFAULTS = 0xf6, START = 0xf4, STOP = 0xf5,
    SET_SCAN = 0xf0, SET_RATE = 0xf3, GET_ID = 0xf2,
    POLL_LIMIT = 100000
};

static struct input_state state;

static bool send(uint16_t port, uint8_t data) {
    for (unsigned i = 0; i < POLL_LIMIT; ++i) {
        if (!(in8(CONTROL) & BUSY)) {
            out8(port, data);
            return true;
        }
        __asm__ volatile("pause");
    }
    return false;
}

/* Initialization only. Drop pre-boot input arriving from the other port. */
static bool receive(bool mouse, uint8_t *data) {
    for (unsigned i = 0; i < POLL_LIMIT; ++i) {
        uint8_t status = in8(CONTROL);
        if (status & READABLE) {
            uint8_t value = in8(DATA);
            if (((status & AUX) != 0) == mouse && !(status & 0xc0)) {
                *data = value;
                return true;
            }
        }
        __asm__ volatile("pause");
    }
    return false;
}

static bool command(bool mouse, uint8_t data) {
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t response;
        if ((mouse && !send(CONTROL, WRITE_MOUSE)) ||
            !send(DATA, data) || !receive(mouse, &response))
            return false;
        if (response != RESEND)
            return response == ACK;
    }
    return false;
}

static bool configure(uint8_t config) {
    return send(CONTROL, SET_CONFIG) && send(DATA, config);
}

static bool init_mouse(void) {
    if (!send(CONTROL, ENABLE_AUX) || !command(true, DEFAULTS))
        return false;

    /* IntelliMouse detection. A standard mouse keeps its three-byte protocol. */
    const uint8_t rates[] = {200, 100, 80};
    for (unsigned i = 0; i < sizeof rates; ++i) {
        if (!command(true, SET_RATE) || !command(true, rates[i]))
            return false;
    }
    uint8_t id;
    if (!command(true, GET_ID) || !receive(true, &id) || (id != 0 && id != 3))
        return false;
    state.wheel_enabled = id == 3;
    return command(true, START);
}

static struct ps2_devices initialize(void) {
    struct ps2_devices devices = {0};
    if (!send(CONTROL, DISABLE_KBD) || !send(CONTROL, DISABLE_AUX))
        return devices;
    for (unsigned i = 0; i < 64 && (in8(CONTROL) & READABLE); ++i)
        (void)in8(DATA);

    uint8_t config;
    if (!send(CONTROL, GET_CONFIG) || !receive(false, &config))
        return devices;
    config &= (uint8_t)~(KBD_IRQ | AUX_IRQ | TRANSLATE);
    if (!configure(config))
        return devices;

    /* Program set 2 with translation disabled until all ACKs are received. */
    devices.keyboard = send(CONTROL, ENABLE_KBD) && command(false, STOP)
        && command(false, SET_SCAN) && command(false, 2);
    devices.mouse = init_mouse();
    if (devices.keyboard)
        devices.keyboard = command(false, START);
    /* The controller translates the keyboard's set 2 stream into the
     * set 1 bytes consumed by input_key_byte in decode.c. */
    config &= (uint8_t)~(KBD_OFF | AUX_OFF);
    config |= devices.keyboard ? TRANSLATE | KBD_IRQ : KBD_OFF;
    config |= devices.mouse ? AUX_IRQ : AUX_OFF;
    if (!configure(config))
        return (struct ps2_devices){0};
    return devices;
}

struct ps2_devices ps2_init(void) {
    struct ps2_devices devices = initialize();
    klog(devices.keyboard && devices.mouse ? "INFO" : "WARNING",
         "PS/2 keyboard=%s mouse=%s", devices.keyboard ? "ready" : "unavailable",
         !devices.mouse ? "unavailable" : state.wheel_enabled ? "wheel" : "ready");
    return devices;
}

void ps2_interrupt(void) {
    /* Status determines the source even if both interrupts are pending. */
    for (unsigned i = 0; i < 32; ++i) {
        uint8_t status = in8(CONTROL);
        if (!(status & READABLE))
            break;
        uint8_t data = in8(DATA);
        if (status & 0xc0) { /* timeout or parity error */
            state.packet_used = 0;
            state.extended = false;
            state.pause_left = 0;
        } else if (status & AUX) {
            input_mouse_byte(&state, data);
        } else {
            input_key_byte(&state, data);
        }
    }
}

bool ps2_pending(void) {
    return state.count != 0;
}

/* Copy out one event with interrupts masked. The desktop can then
 * dispatch it with input re-enabled, even if drawing takes many ticks. */
bool input_poll(struct input_event *out) {
    uint64_t flags = irq_save();
    bool taken = input_take(&state, out);
    irq_restore(flags);
    return taken;
}

uint64_t input_dropped(void) {
    uint64_t flags = irq_save();
    uint64_t dropped = state.dropped;
    irq_restore(flags);
    return dropped;
}
