#ifndef YUTI_INPUT_PS2_H
#define YUTI_INPUT_PS2_H

#include <stdbool.h>

/* platform.c calls these with interrupts disabled. Both the keyboard
 * and mouse IRQs drain the same controller through ps2_interrupt. */
struct ps2_devices { bool keyboard, mouse; };
struct ps2_devices ps2_init(void);
void ps2_interrupt(void);
bool ps2_pending(void);

#endif
