bits 16
org 0x7c00

start:
    cli

    lgdt [gdt_descriptor]

    mov eax, cr0
    or eax, 1
    mov cr0, eax

    jmp 0x08:protected_mode

bits 32

protected_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax

    mov edi, 0xb8000

    mov word [edi], 0x0741

hang:
    cli
    hlt
    jmp hang

align 8

gdt_start:
    dq 0

    ; Code segment
    dw 0xffff
    dw 0
    db 0
    db 10011010b
    db 11001111b
    db 0

    ; Data segment
    dw 0xffff
    dw 0
    db 0
    db 10010010b
    db 11001111b
    db 0

gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start 

times 510 - ($ - $$) db 0
dw 0xaa55
