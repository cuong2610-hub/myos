; ============================================================
; MyOS v2.1 interrupt entry points
; ============================================================
[BITS 32]

global isr_default
global isr_exception_common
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
; Exception stubs normalize the stack to vector,error-code.
; ------------------------------------------------------------

%macro ISR_NOERR 1
    global isr_exc_%1
isr_exc_%1:
    push dword 0
    push dword %1
    jmp isr_exception_common
%endmacro

; ------------------------------------------------------------
; Exception handlers WITH CPU error code:
; 8, 10-14, 17, 21 (#CP), 29 (#VC), 30 (#SX).
; ------------------------------------------------------------

%macro ISR_ERR 1
    global isr_err_%1
isr_err_%1:
    push dword %1
    jmp isr_exception_common
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR 8
ISR_NOERR 9
ISR_ERR 10
ISR_ERR 11
ISR_ERR 12
ISR_ERR 13
ISR_ERR 14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR 17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR 21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR 29
ISR_ERR 30
ISR_NOERR 31

isr_default:
    push dword 0
    push dword 255
    jmp isr_exception_common

isr_exception_common:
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

    ; Pass saved registers/frame, error code, then vector (cdecl).
    push esp
    push dword [esp + 56]
    push dword [esp + 56]
    call exception_handler
    add esp, 12
    mov esp, eax
    pop gs
    pop fs
    pop es
    pop ds
    popa
    ; A returning Ring 3 fault switches to a scheduler frame, which has no
    ; normalized vector/error words. Kernel exceptions halt in C.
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
