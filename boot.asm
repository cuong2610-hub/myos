[BITS 16]
[ORG 0x7C00]

; ============================================================
; MyOS Stage 1 MBR Bootloader
; Loads Stage 2 bootloader right after the MBR at 0x7E00 and jumps to it.
; ============================================================

%ifndef STAGE2_SECTORS
%define STAGE2_SECTORS 4
%endif

STAGE2_SEGMENT equ 0x07E0
STAGE2_ADDRESS equ 0x7E00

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
; Load Stage 2 bootloader, one sector at a time.
; ------------------------------------------------------------

    mov word [sectors_left], STAGE2_SECTORS
    mov word [load_segment], STAGE2_SEGMENT
    mov dword [dap_lba], 1

load_stage2:
    cmp word [sectors_left], 0
    je stage2_loaded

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
    jmp load_stage2

stage2_loaded:
    mov dl, [boot_drive]
    jmp 0x0000:STAGE2_ADDRESS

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
    dw STAGE2_SEGMENT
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
