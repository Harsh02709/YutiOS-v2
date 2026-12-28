bits 64
default rel
section .text

global context_switch, worker_entry, check_context
extern worker_run, worker_yield

; SysV AMD64. Caller-saved registers are already the C caller's responsibility.
; Interrupts remain enabled. IRQ code saves the entire integer context and
; never uses the scheduler, even if an interrupt lands between these moves.
context_switch:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    ; The return address lives on the stack too. Swapping RSP changes
    ; which caller resumes when RET runs below. A new worker's stack
    ; is prepared by worker_start in kernel/scheduler/workers.c.
    mov [rdi], rsp
    mov rsp, rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; A synthetic saved context returns here with the stack top page aligned.
; Pass the alignment to C for the boot check and enter with rsp % 16 == 8.
worker_entry:
    mov rdi, rsp
    and edi, 15
    call worker_run
    ud2

; Exercise all six nonvolatile registers across a real switch. Deriving the
; sentinels from RSP gives simultaneous probes distinct values on each stack.
check_context:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp, 8
    lea rbp, [rsp+1]
    lea rbx, [rsp+2]
    lea r12, [rsp+3]
    lea r13, [rsp+4]
    lea r14, [rsp+5]
    lea r15, [rsp+6]
    call worker_yield
    xor eax, eax
    mov rdx, rsp
%macro verify 1
    inc rdx
    cmp %1, rdx
    jne .done
%endmacro
    verify rbp
    verify rbx
    verify r12
    verify r13
    verify r14
    verify r15
    inc eax
.done:
    add rsp, 8
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
section .note.GNU-stack noalloc noexec nowrite progbits
