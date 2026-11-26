[BITS 16]
[ORG 0x7C00]

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 1
%endif

KERNEL_SEGMENT equ 0x1000
KERNEL_ADDRESS equ 0x10000

E820_COUNT equ 0x0500
E820_MAP   equ 0x0504

start:
    cli
    cld

    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00

    mov [boot_drive], dl

; ------------------------------------------------------------
; Check INT 13h Extensions
; ------------------------------------------------------------

    mov dl, [boot_drive]
    mov ah, 0x41
    mov bx, 0x55AA
    int 0x13

    jc disk_error
    cmp bx, 0xAA55
    jne disk_error
    test cx, 1
    jz disk_error

; ------------------------------------------------------------
; Load kernel, one sector at a time.
; This avoids BIOS transfer-size and 64 KiB-boundary problems.
; ------------------------------------------------------------

    mov word [sectors_left], KERNEL_SECTORS
    mov word [load_segment], KERNEL_SEGMENT
    mov dword [dap_lba], 1

load_kernel:
    cmp word [sectors_left], 0
    je kernel_loaded

    mov ax, [load_segment]
    mov [dap_segment], ax

    mov si, dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13

    jc disk_error

    add word [load_segment], 0x20
    inc dword [dap_lba]
    dec word [sectors_left]
    jmp load_kernel

kernel_loaded:

; ------------------------------------------------------------
; Enable A20 line
; ------------------------------------------------------------

    call enable_a20

; ------------------------------------------------------------
; E820 memory map
; ------------------------------------------------------------

    xor ax, ax
    mov es, ax
    mov di, E820_MAP
    xor ebx, ebx
    xor bp, bp
    mov word [sectors_left], 0
    ; Default the optional extended attributes field to enabled for BIOSes
    ; that return only the original 20-byte E820 record.
    mov dword [es:di + 20], 1

e820_loop:
    cmp word [sectors_left], 32
    jae e820_done

    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    int 0x15

    jc e820_done
    cmp eax, 0x534D4150
    jne e820_done
    inc word [sectors_left]

    ; Ignore an entry BIOS has explicitly marked invalid. If the BIOS only
    ; returned 20 bytes, the initialized attributes field remains enabled.
    cmp ecx, 24
    jb .e820_entry_valid
    test dword [es:di + 20], 1
    jz .e820_skip_entry
.e820_entry_valid:
    add di, 24
    inc bp
    jmp .e820_continue

.e820_skip_entry:
    ; Reuse this slot; E820_COUNT counts only valid entries.
.e820_continue:

    ; Reset the optional field before the next BIOS call.
    mov dword [es:di + 20], 1

    test ebx, ebx
    jnz e820_loop

e820_done:
    mov [E820_COUNT], bp

; ------------------------------------------------------------
; Protected Mode
; ------------------------------------------------------------

    cli
    lgdt [gdt_descriptor]

    mov eax, cr0
    or eax, 1
    mov cr0, eax

    jmp 0x08:protected_mode

[BITS 32]

protected_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov esp, 0x90000

    mov eax, KERNEL_ADDRESS
    jmp eax

[BITS 16]

; ------------------------------------------------------------
; A20 enable (compact)
; ------------------------------------------------------------

enable_a20:
    call .a20_test
    jnc .a20_done

    ; Fast A20 gate (port 0x92).
    in al, 0x92
    or al, 2
    and al, 0xFE
    out 0x92, al
    call .a20_test
    jnc .a20_done

    ; Keyboard-controller fallback. Every status wait is bounded.
    call .kbc_wait_input
    jc .a20_failed
    mov al, 0xAD
    out 0x64, al
    call .kbc_wait_input
    jc .a20_failed
    mov al, 0xD0
    out 0x64, al
    call .kbc_wait_output
    jc .a20_failed
    in al, 0x60
    mov bl, al
    call .kbc_wait_input
    jc .a20_failed
    mov al, 0xD1
    out 0x64, al
    call .kbc_wait_input
    jc .a20_failed
    mov al, bl
    or al, 2
    out 0x60, al
    call .kbc_wait_input
    jc .a20_failed
    mov al, 0xAE
    out 0x64, al
    call .kbc_wait_input
    jc .a20_failed
    call .a20_test
    jc .a20_failed

.a20_done:
    clc
    ret

.a20_failed:
    jmp disk_error

.a20_test:
    push ax
    push di
    push es
    mov ax, 0xFFFF
    mov es, ax
    mov di, 0x0510              ; physical 0x100500
    push word [0x0500]
    push word [es:di]
    mov byte [0x0500], 0
    mov byte [es:di], 0xFF
    cmp byte [0x0500], 0xFF
    pop word [es:di]
    pop word [0x0500]
    pop es
    pop di
    pop ax
    je .a20_test_disabled
    clc
    ret
.a20_test_disabled:
    stc
    ret

.kbc_wait_input:
    mov cx, 0xFFFF
.kbc_input_loop:
    in al, 0x64
    test al, 2
    jz .kbc_ready
    loop .kbc_input_loop
    stc
    ret
.kbc_wait_output:
    mov cx, 0xFFFF
.kbc_output_loop:
    in al, 0x64
    test al, 1
    jnz .kbc_ready
    loop .kbc_output_loop
    stc
    ret
.kbc_ready:
    clc
    ret

; ------------------------------------------------------------
; GDT
; ------------------------------------------------------------

gdt:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF

gdt_descriptor:
    dw gdt_descriptor - gdt - 1
    dd gdt

; ------------------------------------------------------------
; Disk Address Packet
; ------------------------------------------------------------

align 4

dap:
    db 0x10
    db 0x00
    dw 0x0001
    dw 0x0000
dap_segment:
    dw KERNEL_SEGMENT
dap_lba:
    dd 0x00000001
    dd 0x00000000

boot_drive:
    db 0

sectors_left:
    dw 0

load_segment:
    dw 0

; ------------------------------------------------------------
; Disk error marker
; ------------------------------------------------------------

disk_error:
    mov ax, 0xB800
    mov es, ax
    mov word [es:0], 0x4F58

hang:
    cli
    hlt
    jmp hang

times 510 - ($ - $$) db 0
dw 0xAA55
