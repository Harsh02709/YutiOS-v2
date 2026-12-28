#ifndef YUTI_USER_H
#define YUTI_USER_H

/* Both sides of int 0x80 use these numbers. In user/runtime.h, RAX holds
 * the request and then the reply. RDI carries one argument, such as a byte
 * offset into the input snapshot. Keep existing numbers stable. */
enum user_call { USER_TICKS, USER_EXIT, USER_PUTCHAR, USER_READ_BYTE, USER_SLICES,
                 USER_SEND, USER_RECEIVE };
enum { USER_OUTPUT = 128, USER_INPUT_MAX = 4095 };

#endif
