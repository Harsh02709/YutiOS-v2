bits 64
default rel

section .text
global load_tables
extern dispatch_interrupt

; System V AMD64: rdi = GDTR, rsi = IDTR, interrupts masked.
load_tables:
    lgdt [rdi]
    push qword 0x08
    lea rax, [rel .reload_cs]
    push rax
    retfq
.reload_cs:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov ax, 0x18
    ltr ax
    lidt [rsi]
    ret

; Normalize vectors with and without CPU-pushed error codes to the same frame.
%macro vector 1
isr_%1:
%if %1 != 8 && (%1 < 10 || %1 > 14) && %1 != 17 && %1 != 21 && %1 != 29 && %1 != 30
    push qword 0
%endif
    push qword %1
    jmp isr_common
%endmacro

%assign i 0
%rep 256
    vector i
%assign i i+1
%endrep

; See struct interrupt_frame in trap.h. Kernel code uses only general
; registers, SysV calling convention, no red zone, no floating-point state.
isr_common:
    cld
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    ; The C handler gets the live frame, including the return address.
    ; RBX survives the call and restores the exact stack after alignment.
    mov rdi, rsp
    mov rbx, rsp
    and rsp, -16
    call dispatch_interrupt
    mov rsp, rbx
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    ; Skip the vector and error code. IRETQ expects RIP at the top.
    add rsp, 16
    iretq

section .rodata
align 8
global vector_table
vector_table:
%assign i 0
%rep 256
    dq isr_%+i
%assign i i+1
%endrep

section .note.GNU-stack noalloc noexec nowrite progbits
