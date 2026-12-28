bits 64
global _start
extern kernel_main
section .text
; Limine has already entered 64-bit mode and mapped this ELF. Keep interrupts
; masked until platform_init installs our own handlers. C expects the direction
; flag clear and a 16-byte aligned stack immediately before the call.
_start:
    cli
    cld
    lea rsp, [rel stack_top]
    xor ebp, ebp
    call kernel_main
.stop:
    cli
    hlt
    jmp .stop

section .bss
align 16
resb 128 * 1024
stack_top:
