; ============================================================
; MyOS v2.1 interrupt entry points
; ============================================================
[BITS 32]

global isr_default
global isr_timer
global isr_keyboard
global isr_mouse
global isr_syscall

extern interrupt_handler
extern timer_interrupt
extern syscall_handler
extern mouse_interrupt_handler
extern exception_handler

; ------------------------------------------------------------
; Default handler (no error code)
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

    push dword 0          ; dummy error code for uniform frame
    push esp
    call exception_handler
    add esp, 8

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd

; ------------------------------------------------------------
; Exception handlers WITH error code (CPU-pushed)
; Vectors: 8=#DF, 10=#TS, 11=#NP, 12=#SS, 13=#GP, 14=#PF, 16=#MF, 17=#AC
; Each pushes error code, then jumps to common handler
; ------------------------------------------------------------

%macro ISR_ERR 1
    global isr_err_%1
isr_err_%1:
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

    ; Error code already on stack from CPU
    push esp
    call exception_handler
    add esp, 8

    pop gs
    pop fs
    pop es
    pop ds
    popa
    add esp, 4          ; pop error code
    iretd
%endmacro

ISR_ERR 8       ; #DF - Double Fault
ISR_ERR 10      ; #TS - Invalid TSS
ISR_ERR 11      ; #NP - Segment Not Present
ISR_ERR 12      ; #SS - Stack Segment Fault
ISR_ERR 13      ; #GP - General Protection Fault
ISR_ERR 14      ; #PF - Page Fault
ISR_ERR 16      ; #MF - x87 FPU Floating-Point Error
ISR_ERR 17      ; #AC - Alignment Check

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
; syscall_handler returns the saved frame of the task selected to run.
; It may be the caller's frame (ordinary syscall) or another task's frame
; (yield, sleep, or exit). Both kernel and Ring 3 frames use this prefix;
; a Ring 3 frame additionally contains ESP/SS for IRETD to restore.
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

    mov esp, eax

    pop gs
    pop fs
    pop es
    pop ds
    popa
    iretd
