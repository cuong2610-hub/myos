/*
 * User programs are linked as PE images at the same virtual address where the
 * ELF loader places them. tools/elfwrap converts the flat image into ELF32.
 *
 * Everything lives in one output section: MSYS2's PE linker only adds the
 * image base to absolute references inside the first section, and a single
 * section also keeps the flat binary compact (no 32 MiB gap at the base).
 */
SECTIONS
{
    . = 0x02000000;

    .text ALIGN(16) :
    {
        *(.text*)
        *(.rdata*)
        *(.rodata*)
        *(.data*)
        *(.bss*)
        *(COMMON)
    }

    __image_end = ALIGN(., 4096);

    /DISCARD/ :
    {
        *(.comment*)
        *(.reloc*)
        *(.eh_frame*)
        *(.eh_fram*)
        *(.idata*)
        *(.edata*)
        *(.debug*)
    }
}
