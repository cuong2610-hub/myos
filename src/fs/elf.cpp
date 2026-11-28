#include "fs/elf.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "kernel/config.h"

// ============================================================
// ELF32 executable loader
//
// Only statically linked ET_EXEC images for i386 are accepted. Every PT_LOAD
// segment must live inside the private user window, and the entry point must
// be mapped after loading.
// ============================================================

static const unsigned char elf_ident[4] = {0x7F, 'E', 'L', 'F'};

bool elf_inspect(
    const void* image,
    unsigned int size,
    unsigned int* entry_out,
    unsigned int* image_end_out
)
{
    if (image == 0 || size < sizeof(Elf32Header))
    {
        return false;
    }

    const Elf32Header* header = (const Elf32Header*)image;
    for (unsigned int i = 0; i < 4; i++)
    {
        if (header->ident[i] != elf_ident[i])
        {
            return false;
        }
    }
    if (header->ident[4] != ELF_CLASS_32 ||
        header->ident[5] != ELF_DATA_LSB ||
        header->ident[6] != 1)
    {
        return false;
    }
    if (header->type != ELF_TYPE_EXEC ||
        header->machine != ELF_MACHINE_386 ||
        header->version != 1)
    {
        return false;
    }
    if (header->ehsize != sizeof(Elf32Header) ||
        header->phentsize != sizeof(Elf32ProgramHeader) ||
        header->phnum == 0 ||
        header->phnum > 32)
    {
        return false;
    }

    unsigned int ph_size =
        (unsigned int)header->phnum * sizeof(Elf32ProgramHeader);
    if (header->phoff > size || ph_size > size - header->phoff)
    {
        return false;
    }

    if (header->entry < USER_BASE || header->entry >= USER_STACK_BOTTOM)
    {
        return false;
    }

    const Elf32ProgramHeader* programs =
        (const Elf32ProgramHeader*)((const unsigned char*)image + header->phoff);

    unsigned int image_end = USER_BASE;
    unsigned int load_count = 0;

    for (unsigned int i = 0; i < header->phnum; i++)
    {
        const Elf32ProgramHeader& ph = programs[i];
        if (ph.type != ELF_PT_LOAD)
        {
            continue;
        }

        load_count++;
        if (ph.filesz > ph.memsz || ph.memsz == 0)
        {
            return false;
        }
        if (ph.offset > size || ph.filesz > size - ph.offset)
        {
            return false;
        }
        if (ph.vaddr < USER_BASE ||
            ph.vaddr >= USER_STACK_BOTTOM ||
            ph.memsz > USER_STACK_BOTTOM - ph.vaddr)
        {
            return false;
        }
        if (ph.align != 0 && (ph.align & (ph.align - 1)) != 0)
        {
            return false;
        }

        unsigned int end = ph.vaddr + ph.memsz;
        if (end > image_end)
        {
            image_end = end;
        }
    }

    if (load_count == 0 || image_end <= USER_BASE)
    {
        return false;
    }

    if (entry_out != 0) *entry_out = header->entry;
    if (image_end_out != 0) *image_end_out = image_end;
    return true;
}

bool elf_load(
    AddressSpace* space,
    const void* image,
    unsigned int size,
    unsigned int* entry_out,
    unsigned int* image_end_out
)
{
    unsigned int entry = 0;
    unsigned int image_end = 0;
    if (!elf_inspect(image, size, &entry, &image_end))
    {
        return false;
    }
    if (space == 0)
    {
        return false;
    }

    const Elf32Header* header = (const Elf32Header*)image;
    const Elf32ProgramHeader* programs =
        (const Elf32ProgramHeader*)((const unsigned char*)image + header->phoff);

    for (unsigned int i = 0; i < header->phnum; i++)
    {
        const Elf32ProgramHeader& ph = programs[i];
        if (ph.type != ELF_PT_LOAD)
        {
            continue;
        }

        unsigned int flags = (ph.flags & ELF_PF_WRITE)
            ? PAGE_FLAGS_USER_RW
            : PAGE_FLAGS_USER_RO;

        unsigned int first_page = ph.vaddr & 0xFFFFF000;
        unsigned int last_page =
            (ph.vaddr + ph.memsz + PAGE_SIZE - 1) & 0xFFFFF000;

        for (unsigned int page = first_page; page < last_page; page += PAGE_SIZE)
        {
            if (!user_space_is_mapped(space, page))
            {
                if (!user_space_map_zeroed(space, page, flags))
                {
                    return false;
                }
            }
        }

        // Copy the file-backed portion. user_space_write goes through the
        // scratch window, so read-only user pages can still be initialized.
        if (ph.filesz != 0)
        {
            if (!user_space_write(
                    space,
                    ph.vaddr,
                    (const unsigned char*)image + ph.offset,
                    ph.filesz))
            {
                return false;
            }
        }
    }

    if (!user_space_is_mapped(space, entry))
    {
        return false;
    }

    if (entry_out != 0) *entry_out = entry;
    if (image_end_out != 0) *image_end_out = image_end;
    return true;
}
