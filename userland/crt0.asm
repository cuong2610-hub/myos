; ============================================================
; MyOS ELF userland entry point (i386, freestanding, cdecl)
; ============================================================
[BITS 32]

global _start
extern user_main
extern sys_exit

section .text
_start:
    ; The kernel builds: [esp] = argc, [esp+4] = argv.
    mov eax, [esp]
    lea ebx, [esp + 4]

    ; user_main(int argc, char** argv)
    push ebx
    push eax
    call user_main
    add esp, 8

    ; Exit with the value returned by user_main.
    push eax
    call sys_exit

.hang:
    hlt
    jmp .hang
