#pragma once

#include "mm/user_space.h"

#define ELF_MAGIC 0x464C457FU

#define ELF_CLASS_32 1
#define ELF_DATA_LSB 1
#define ELF_TYPE_EXEC 2
#define ELF_MACHINE_386 3
#define ELF_PT_LOAD 1
#define ELF_PF_WRITE 2

struct Elf32Header
{
    unsigned char ident[16];
    unsigned short type;
    unsigned short machine;
    unsigned int version;
    unsigned int entry;
    unsigned int phoff;
    unsigned int shoff;
    unsigned int flags;
    unsigned short ehsize;
    unsigned short phentsize;
    unsigned short phnum;
    unsigned short shentsize;
    unsigned short shnum;
    unsigned short shstrndx;
} __attribute__((packed));

struct Elf32ProgramHeader
{
    unsigned int type;
    unsigned int offset;
    unsigned int vaddr;
    unsigned int paddr;
    unsigned int filesz;
    unsigned int memsz;
    unsigned int flags;
    unsigned int align;
} __attribute__((packed));

// Validate an ELF32 i386 executable without touching memory.
bool elf_inspect(
    const void* image,
    unsigned int size,
    unsigned int* entry_out,
    unsigned int* image_end_out
);

// Load all PT_LOAD segments into a private address space.
bool elf_load(
    AddressSpace* space,
    const void* image,
    unsigned int size,
    unsigned int* entry_out,
    unsigned int* image_end_out
);
