; ============================================================
; MyOS v2.1 interrupt entry points
; ============================================================
[BITS 32]

global isr_default
global isr_timer
global isr_keyboard
global isr_mouse
global isr_syscall
global start_user_test
global syscall_exit_to_kernel

extern interrupt_handler
extern timer_interrupt
extern syscall_handler
extern syscall_exit_pending
extern saved_user_return_esp
extern user_test_finished
extern scheduler_enabled
extern run_user_test
extern mouse_interrupt_handler
extern saved_kernel_regs

; ------------------------------------------------------------
; Default handler
; ------------------------------------------------------------

isr_default:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; Timer IRQ0
; ------------------------------------------------------------

isr_timer:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp
    call timer_interrupt
    add esp, 4

    mov esp, eax

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; Keyboard IRQ1
; ------------------------------------------------------------

isr_keyboard:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    call interrupt_handler

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; PS/2 mouse IRQ12
; ------------------------------------------------------------

isr_mouse:
    pusha
    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    call mouse_interrupt_handler

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; INT 0x80 syscall gate
;
; For a normal syscall from Ring 3, IRET restores EIP/CS/EFLAGS
; and also the saved user ESP/SS automatically.
;
; For syscall 4 (exit), syscall_handler sets syscall_exit_pending.
; We then deliberately do NOT IRET to Ring 3. Instead we restore
; kernel data segments and jump to a kernel trampoline which changes
; back to the shell's saved stack and returns normally.
; ------------------------------------------------------------

isr_syscall:
    pusha

    push ds
    push es
    push fs
    push gs

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax

    push esp
    call syscall_handler
    add esp, 4

    cmp byte [syscall_exit_pending], 0
    je .normal_return

    mov byte [syscall_exit_pending], 0

    ; Discard saved segment registers and PUSHA.
    pop gs
    pop fs
    pop es
    pop ds
    popa

    jmp syscall_exit_to_kernel

.normal_return:
    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; start_user_test
;
; At entry ESP points directly at the shell caller's return address.
; Save that ESP so syscall_exit_to_kernel can restore it and RET.
; ------------------------------------------------------------

start_user_test:
    cli

    ; Save the original shell return address stack pointer.
    mov [saved_user_return_esp], esp

    ; Preserve all registers from the shell call. A C++ caller
    ; expects the callee-saved registers to survive this function.
    pushad
    mov [saved_kernel_regs], esp

    call run_user_test

.hang:
    hlt
    jmp .hang

; ------------------------------------------------------------
; Kernel return trampoline
; ------------------------------------------------------------

syscall_exit_to_kernel:
    call user_test_finished

    ; Restore the exact register state from the shell call.
    mov esp, [saved_kernel_regs]
    popad

    mov byte [syscall_exit_pending], 0

    ; IRQ0 remains masked until the shell loop has returned from
    ; run_command(). This prevents a timer interrupt from landing
    ; between restoring the saved registers and RET.
    ret
