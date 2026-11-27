[BITS 16]
[ORG 0x7E00]

; ============================================================
; MyOS Stage 2 Bootloader
; - Validates kernel & initrd memory layout bounds
; - Loads kernel to 0x10000
; - Enables A20
; - Queries BIOS E820 memory map to 0x0500 / 0x0504
; - Loads USTAR initrd to 0x110000 via low bounce buffer + Unreal Mode
; - Publishes InitrdBootInfo at 0x0900
; - Enters 32-bit Protected Mode and jumps to kernel at 0x10000
; ============================================================

%ifndef KERNEL_LBA
%define KERNEL_LBA 5
%endif

%ifndef KERNEL_SECTORS
%define KERNEL_SECTORS 1
%endif

%ifndef INITRD_LBA
%define INITRD_LBA (KERNEL_LBA + KERNEL_SECTORS)
%endif

%ifndef INITRD_SECTORS
%define INITRD_SECTORS 0
%endif

%ifndef INITRD_SIZE
%define INITRD_SIZE 0
%endif

KERNEL_SEGMENT     equ 0x1000
KERNEL_ADDRESS     equ 0x10000
KERNEL_MAX_SECTORS equ ((0x88000 - KERNEL_ADDRESS) / 512)

E820_COUNT         equ 0x0500
E820_MAP           equ 0x0504

INITRD_INFO_ADDR   equ 0x0900
INITRD_INFO_MAGIC  equ 0x494E5244
INITRD_INFO_VER    equ 1
INITRD_PHYS_ADDR   equ 0x110000
INITRD_MAX_SIZE    equ (0x200000 - 0x110000)
INITRD_MAX_SECTORS equ (INITRD_MAX_SIZE / 512)

INITRD_FLAG_PRESENT   equ 1
INITRD_FLAG_TOO_LARGE equ 2

BOUNCE_SEGMENT     equ 0x0900
BOUNCE_PHYS_ADDR   equ 0x9000

stage2_start:
    cli
    cld

    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00

    mov [boot_drive], dl

; ------------------------------------------------------------
; Validate kernel fits before early stack/bitmap limit (0x88000)
; ------------------------------------------------------------

    mov eax, KERNEL_SECTORS
    test eax, eax
    jz boot_error
    cmp eax, KERNEL_MAX_SECTORS
    ja boot_error

; ------------------------------------------------------------
; Load kernel, one sector at a time, to 0x10000.
; ------------------------------------------------------------

    mov word [sectors_left], KERNEL_SECTORS
    mov word [load_segment], KERNEL_SEGMENT
    mov dword [dap_lba], KERNEL_LBA

load_kernel:
    cmp word [sectors_left], 0
    je kernel_loaded

    mov ax, [load_segment]
    mov [dap_segment], ax

    mov si, dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc boot_error

    add word [load_segment], 0x20
    inc dword [dap_lba]
    dec word [sectors_left]
    jmp load_kernel

kernel_loaded:

; ------------------------------------------------------------
; Enable A20 line (needed before copying initrd above 1 MiB)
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
    mov dword [es:di + 20], 1
    test ebx, ebx
    jnz e820_loop

e820_done:
    mov [E820_COUNT], bp

; ------------------------------------------------------------
; Populate InitrdBootInfo at 0x0900 and load initrd to 0x110000
; ------------------------------------------------------------

    xor ax, ax
    mov ds, ax
    mov es, ax

    mov dword [INITRD_INFO_ADDR + 0],  INITRD_INFO_MAGIC
    mov dword [INITRD_INFO_ADDR + 4],  INITRD_INFO_VER
    mov dword [INITRD_INFO_ADDR + 8],  INITRD_PHYS_ADDR
    mov dword [INITRD_INFO_ADDR + 12], 0
    mov dword [INITRD_INFO_ADDR + 16], INITRD_MAX_SIZE
    mov dword [INITRD_INFO_ADDR + 20], 0

    mov eax, INITRD_SIZE
    test eax, eax
    jz initrd_done
    mov ecx, INITRD_SECTORS
    test ecx, ecx
    jz initrd_done

    ; Enforce memory bounds: never overwrite PMM memory at >= 0x200000.
    cmp eax, INITRD_MAX_SIZE
    ja initrd_too_large
    cmp ecx, INITRD_MAX_SECTORS
    ja initrd_too_large

    mov word [sectors_left], cx
    mov dword [dap_lba], INITRD_LBA
    mov dword [initrd_dst], INITRD_PHYS_ADDR

load_initrd_loop:
    cmp word [sectors_left], 0
    je initrd_loaded

    mov word [dap_segment], BOUNCE_SEGMENT
    mov si, dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc boot_error

    call copy_sector_to_high

    add dword [initrd_dst], 512
    inc dword [dap_lba]
    dec word [sectors_left]
    jmp load_initrd_loop

initrd_loaded:
    mov dword [INITRD_INFO_ADDR + 12], INITRD_SIZE
    mov dword [INITRD_INFO_ADDR + 20], INITRD_FLAG_PRESENT
    jmp initrd_done

initrd_too_large:
    mov dword [INITRD_INFO_ADDR + 12], 0
    mov dword [INITRD_INFO_ADDR + 20], INITRD_FLAG_TOO_LARGE

initrd_done:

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
; Copy 512 bytes from BOUNCE_PHYS_ADDR (0x9000) to [initrd_dst]
; Refreshes Unreal Mode 4 GiB limits on DS/ES every sector so BIOS
; INT 13h cannot break high-memory copying.
; ------------------------------------------------------------

copy_sector_to_high:
    cli
    lgdt [gdt_descriptor]

    mov eax, cr0
    or eax, 1
    mov cr0, eax

    mov bx, 0x10
    mov ds, bx
    mov es, bx

    and al, 0xFE
    mov cr0, eax

    jmp 0x0000:.unreal_ready
.unreal_ready:
    xor ax, ax
    mov ds, ax
    mov es, ax

    mov esi, BOUNCE_PHYS_ADDR
    mov edi, [initrd_dst]
    mov ecx, 128
    cld
    a32 rep movsd
    ret

; ------------------------------------------------------------
; A20 enable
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
    jmp boot_error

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
; Disk Address Packet & state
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
    dd KERNEL_LBA
    dd 0x00000000

boot_drive:
    db 0

sectors_left:
    dw 0

load_segment:
    dw 0

initrd_dst:
    dd INITRD_PHYS_ADDR

; ------------------------------------------------------------
; Boot error marker
; ------------------------------------------------------------

boot_error:
    mov ax, 0xB800
    mov es, ax
    mov word [es:0], 0x4F58

hang:
    cli
    hlt
    jmp hang
