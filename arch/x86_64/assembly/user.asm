bits 64
default rel

section .bss
align 8
kernel_sp: resq 1

section .text
global probe_enter, probe_leave
; Single CPU, one synchronous group at a time. IRQ0 can replace the user
; frame and CR3. All roots share supervisor mappings for the kernel stack.
; RDI = private CR3, RSI = user RIP, RDX = user RSP.
probe_enter:
    pushfq
    cli
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov rax, cr3
    push rax
    mov [kernel_sp], rsp
    mov cr3, rdi
    mov ax, 0x2b
    mov ds, ax
    mov es, ax
    ; Build the five words IRETQ consumes on a privilege change. The
    ; stack grows down, so the last push supplies the first user RIP.
    push qword 0x2b
    push rdx
    push qword 0x202            ; IF set, IOPL zero
    push qword 0x33
    push rsi
    ; Clear the kernel's register values before user code can read them.
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    xor r8d, r8d
    xor r9d, r9d
    xor r10d, r10d
    xor r11d, r11d
    xor r12d, r12d
    xor r13d, r13d
    xor r14d, r14d
    xor r15d, r15d
    iretq

; Called on the TSS ring 0 entry stack. Exit or a checked protection
; fault abandons that frame and returns to the original kernel caller.
probe_leave:
    cli
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov rsp, [kernel_sp]
    mov qword [kernel_sp], 0
    pop rax
    mov cr3, rax
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    popfq
    ret

; A small relocation-free, trusted program copied into a private RX page.
; These are separate entry points. Every test starts with an empty stack.
section .rodata
align 16
global probe_text, probe_write, probe_execute, probe_guard, probe_high, probe_halt, probe_end
probe_text:
    xor eax, eax               ; 0 = read PIT ticks
    int 0x80
    test rax, rax
    jz .unexpected
    push rax
    mov eax, 99                ; unknown request must be rejected
    int 0x80
    cmp rax, -1
    jne .unexpected
    pop rdi
    inc rdi                    ; report the value via the exit argument
    mov eax, 1                 ; 1 = exit
    int 0x80
.unexpected:
    ud2
probe_write:
    mov byte [rel probe_text], 0
    ud2
probe_execute:
    push qword 0
    jmp rsp
probe_guard:
    mov rax, [rsp]             ; upper stack guard
    ud2
probe_high:
    mov rax, [abs 0xffffffff80000000]  ; supervisor-only kernel page
    ud2
probe_halt:
    hlt                        ; privileged instruction
    ud2
probe_end:
section .note.GNU-stack noalloc noexec nowrite progbits
