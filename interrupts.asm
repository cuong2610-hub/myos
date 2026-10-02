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
