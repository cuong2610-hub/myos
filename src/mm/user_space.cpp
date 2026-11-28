#include "mm/user_space.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "arch/cpu.h"
#include "kernel/config.h"

// ============================================================
// Private user address spaces
//
// The kernel page directory is copied into every process, but the user
// window (PDE 8..15, 0x02000000..0x04000000) is left empty and backed by
// private page tables. Kernel mappings stay supervisor-only.
// ============================================================

static bool scratch_map(unsigned int physical_address)
{
    return map_page_scratch(physical_address);
}

static void scratch_unmap()
{
    unmap_page_scratch();
}

static bool read_directory_entry(
    unsigned int cr3,
    unsigned int index,
    unsigned int* value
)
{
    if (!scratch_map(cr3))
    {
        return false;
    }
    *value = ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[index];
    scratch_unmap();
    return true;
}

static bool write_directory_entry(
    unsigned int cr3,
    unsigned int index,
    unsigned int value
)
{
    if (!scratch_map(cr3))
    {
        return false;
    }
    ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[index] = value;
    scratch_unmap();
    return true;
}

static bool read_table_entry(
    unsigned int table_physical,
    unsigned int index,
    unsigned int* value
)
{
    if (!scratch_map(table_physical))
    {
        return false;
    }
    *value = ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[index];
    scratch_unmap();
    return true;
}

static bool write_table_entry(
    unsigned int table_physical,
    unsigned int index,
    unsigned int value
)
{
    if (!scratch_map(table_physical))
    {
        return false;
    }
    ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[index] = value;
    scratch_unmap();
    return true;
}

AddressSpace* user_space_create(bool embedded)
{
    if ((read_cr3() & 0xFFFFF000) != PAGE_DIRECTORY)
    {
        return 0;
    }

    unsigned int flags = irq_save();

    AddressSpace* space = (AddressSpace*)kmalloc(sizeof(AddressSpace));
    unsigned int cr3 = alloc_page();
    unsigned int low_table = embedded ? alloc_page() : 0;

    if (space == 0 || cr3 == 0 || (embedded && low_table == 0))
    {
        if (low_table != 0) free_page(low_table);
        if (cr3 != 0) free_page(cr3);
        if (space != 0) kfree(space);
        irq_restore(flags);
        return 0;
    }

    // Build the private page directory.
    if (!scratch_map(cr3))
    {
        free_page(low_table);
        free_page(cr3);
        kfree(space);
        irq_restore(flags);
        return 0;
    }

    volatile unsigned int* new_directory =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    volatile unsigned int* kernel_directory =
        (volatile unsigned int*)RECURSIVE_PAGE_DIRECTORY;

    for (unsigned int i = 0; i < 1024; i++)
    {
        new_directory[i] = 0;
    }
    for (unsigned int i = 0; i < 1023; i++)
    {
        if (i >= USER_PDE_FIRST && i <= USER_PDE_LAST)
        {
            continue;
        }
        new_directory[i] = kernel_directory[i] & ~PAGE_FLAGS_USER;
    }
    new_directory[1023] = cr3 | PAGE_FLAGS_KERNEL;
    scratch_unmap();

    if (embedded)
    {
        // Give this process a private low table so the embedded Ring 3 code
        // can be exposed read-only without changing the kernel mappings.
        if (!scratch_map(low_table))
        {
            free_page(low_table);
            free_page(cr3);
            kfree(space);
            irq_restore(flags);
            return 0;
        }

        volatile unsigned int* low =
            (volatile unsigned int*)PAGE_TABLE_SCRATCH;
        volatile unsigned int* kernel_low = page_table_entries(0);

        for (unsigned int i = 0; i < 1024; i++)
        {
            low[i] = kernel_low[i] & ~PAGE_FLAGS_USER;
        }

        for (unsigned int address = (unsigned int)&__usertext_start;
             address < (unsigned int)&__usertext_end;
             address += PAGE_SIZE)
        {
            low[(address >> 12) & 0x3FF] =
                (address & 0xFFFFF000) | PAGE_FLAGS_USER_RO;
        }
        for (unsigned int address = (unsigned int)&__userrodata_start;
             address < (unsigned int)&__userrodata_end;
             address += PAGE_SIZE)
        {
            low[(address >> 12) & 0x3FF] =
                (address & 0xFFFFF000) | PAGE_FLAGS_USER_RO;
        }
        scratch_unmap();

        if (!write_directory_entry(cr3, 0, low_table | PAGE_FLAGS_USER_RW))
        {
            free_page(low_table);
            free_page(cr3);
            kfree(space);
            irq_restore(flags);
            return 0;
        }
    }

    space->cr3 = cr3;
    space->refs = 1;
    space->brk_start = USER_BASE;
    space->brk = USER_BASE;
    space->brk_limit = USER_STACK_BOTTOM - PAGE_SIZE;
    space->low_table = low_table;
    space->embedded = embedded;
    space->destroyed = false;

    irq_restore(flags);
    return space;
}

void user_space_add_ref(AddressSpace* space)
{
    if (space == 0)
    {
        return;
    }
    unsigned int flags = irq_save();
    space->refs++;
    irq_restore(flags);
}

void user_space_destroy(AddressSpace* space)
{
    if (space == 0 || space->destroyed)
    {
        return;
    }
    space->destroyed = true;

    unsigned int flags = irq_save();

    for (unsigned int pde_index = USER_PDE_FIRST;
         pde_index <= USER_PDE_LAST;
         pde_index++)
    {
        unsigned int pde = 0;
        if (!read_directory_entry(space->cr3, pde_index, &pde) ||
            !(pde & 1))
        {
            continue;
        }

        unsigned int table_physical = pde & 0xFFFFF000;
        if (!scratch_map(table_physical))
        {
            continue;
        }
        volatile unsigned int* table =
            (volatile unsigned int*)PAGE_TABLE_SCRATCH;
        for (unsigned int pte_index = 0; pte_index < 1024; pte_index++)
        {
            unsigned int pte = table[pte_index];
            if (pte & 1)
            {
                free_page(pte & 0xFFFFF000);
            }
        }
        scratch_unmap();
        free_page(table_physical);
    }

    if (space->low_table != 0)
    {
        free_page(space->low_table);
        space->low_table = 0;
    }

    if (space->cr3 != 0)
    {
        free_page(space->cr3);
        space->cr3 = 0;
    }

    kfree(space);
    irq_restore(flags);
}

void user_space_release(AddressSpace* space)
{
    if (space == 0 || space->destroyed)
    {
        return;
    }

    unsigned int flags = irq_save();
    if (space->refs > 0)
    {
        space->refs--;
    }
    bool destroy = space->refs == 0;
    irq_restore(flags);

    if (destroy)
    {
        user_space_destroy(space);
    }
}

bool user_space_map(
    AddressSpace* space,
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
)
{
    if (space == 0 || space->destroyed)
    {
        return false;
    }

    unsigned int va_page = virtual_address & 0xFFFFF000;
    if (va_page < USER_BASE || va_page >= USER_LIMIT)
    {
        return false;
    }

    unsigned int pde_index = va_page >> 22;
    unsigned int pte_index = (va_page >> 12) & 0x3FF;

    unsigned int saved = irq_save();

    unsigned int pde = 0;
    if (!read_directory_entry(space->cr3, pde_index, &pde))
    {
        irq_restore(saved);
        return false;
    }

    if (!(pde & 1))
    {
        unsigned int table = alloc_page();
        if (table == 0)
        {
            irq_restore(saved);
            return false;
        }
        if (!scratch_map(table))
        {
            free_page(table);
            irq_restore(saved);
            return false;
        }
        volatile unsigned int* entries =
            (volatile unsigned int*)PAGE_TABLE_SCRATCH;
        for (unsigned int i = 0; i < 1024; i++)
        {
            entries[i] = 0;
        }
        scratch_unmap();

        if (!write_directory_entry(
                space->cr3,
                pde_index,
                table | PAGE_FLAGS_USER_RW))
        {
            free_page(table);
            irq_restore(saved);
            return false;
        }
        pde = table | PAGE_FLAGS_USER_RW;
    }

    unsigned int table_physical = pde & 0xFFFFF000;
    if (!write_table_entry(
            table_physical,
            pte_index,
            (physical_address & 0xFFFFF000) | (flags & 0xFFF)))
    {
        irq_restore(saved);
        return false;
    }

    if ((read_cr3() & 0xFFFFF000) == space->cr3)
    {
        invlpg(va_page);
    }

    irq_restore(saved);
    return true;
}

bool user_space_map_zeroed(
    AddressSpace* space,
    unsigned int virtual_address,
    unsigned int flags
)
{
    unsigned int page = alloc_page();
    if (page == 0)
    {
        return false;
    }

    unsigned int saved = irq_save();
    if (!scratch_map(page))
    {
        irq_restore(saved);
        free_page(page);
        return false;
    }
    volatile unsigned int* contents =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    for (unsigned int i = 0; i < PAGE_SIZE / sizeof(unsigned int); i++)
    {
        contents[i] = 0;
    }
    scratch_unmap();
    irq_restore(saved);

    if (!user_space_map(space, virtual_address, page, flags))
    {
        free_page(page);
        return false;
    }
    return true;
}

unsigned int user_space_unmap(
    AddressSpace* space,
    unsigned int virtual_address
)
{
    if (space == 0 || space->destroyed)
    {
        return 0;
    }

    unsigned int va_page = virtual_address & 0xFFFFF000;
    if (va_page < USER_BASE || va_page >= USER_LIMIT)
    {
        return 0;
    }

    unsigned int pde_index = va_page >> 22;
    unsigned int pte_index = (va_page >> 12) & 0x3FF;

    unsigned int saved = irq_save();
    unsigned int pde = 0;
    if (!read_directory_entry(space->cr3, pde_index, &pde) || !(pde & 1))
    {
        irq_restore(saved);
        return 0;
    }

    unsigned int table_physical = pde & 0xFFFFF000;
    unsigned int pte = 0;
    if (!read_table_entry(table_physical, pte_index, &pte) || !(pte & 1))
    {
        irq_restore(saved);
        return 0;
    }

    write_table_entry(table_physical, pte_index, 0);
    if ((read_cr3() & 0xFFFFF000) == space->cr3)
    {
        invlpg(va_page);
    }
    irq_restore(saved);
    return pte & 0xFFFFF000;
}

bool user_space_is_mapped(
    AddressSpace* space,
    unsigned int virtual_address
)
{
    if (space == 0 || space->destroyed)
    {
        return false;
    }

    unsigned int va_page = virtual_address & 0xFFFFF000;
    if (va_page < USER_BASE || va_page >= USER_LIMIT)
    {
        return false;
    }

    unsigned int pde_index = va_page >> 22;
    unsigned int pte_index = (va_page >> 12) & 0x3FF;

    unsigned int saved = irq_save();
    unsigned int pde = 0;
    bool mapped = false;
    if (read_directory_entry(space->cr3, pde_index, &pde) && (pde & 1))
    {
        unsigned int pte = 0;
        if (read_table_entry(pde & 0xFFFFF000, pte_index, &pte))
        {
            mapped = (pte & 1) != 0;
        }
    }
    irq_restore(saved);
    return mapped;
}

unsigned int user_space_get_physical(
    AddressSpace* space,
    unsigned int virtual_address
)
{
    if (space == 0 || space->destroyed)
    {
        return 0;
    }

    unsigned int va_page = virtual_address & 0xFFFFF000;
    if (va_page < USER_BASE || va_page >= USER_LIMIT)
    {
        return 0;
    }

    unsigned int pde_index = va_page >> 22;
    unsigned int pte_index = (va_page >> 12) & 0x3FF;

    unsigned int saved = irq_save();
    unsigned int pde = 0;
    unsigned int physical = 0;
    if (read_directory_entry(space->cr3, pde_index, &pde) && (pde & 1))
    {
        unsigned int pte = 0;
        if (read_table_entry(pde & 0xFFFFF000, pte_index, &pte) && (pte & 1))
        {
            physical = pte & 0xFFFFF000;
        }
    }
    irq_restore(saved);
    return physical;
}

bool user_space_write(
    AddressSpace* space,
    unsigned int virtual_address,
    const void* source,
    unsigned int size
)
{
    if (space == 0 || source == 0)
    {
        return false;
    }

    const unsigned char* src = (const unsigned char*)source;
    unsigned int saved = irq_save();

    while (size > 0)
    {
        unsigned int page_offset = virtual_address & 0xFFF;
        unsigned int chunk = PAGE_SIZE - page_offset;
        if (chunk > size)
        {
            chunk = size;
        }

        unsigned int physical = user_space_get_physical(space, virtual_address);
        if (physical == 0)
        {
            irq_restore(saved);
            return false;
        }
        if (!scratch_map(physical))
        {
            irq_restore(saved);
            return false;
        }

        volatile unsigned char* dst =
            (volatile unsigned char*)(PAGE_TABLE_SCRATCH + page_offset);
        for (unsigned int i = 0; i < chunk; i++)
        {
            dst[i] = src[i];
        }
        scratch_unmap();

        virtual_address += chunk;
        src += chunk;
        size -= chunk;
    }

    irq_restore(saved);
    return true;
}

bool user_space_setup_stack(
    AddressSpace* space,
    unsigned int* initial_esp,
    const char* program_name
)
{
    if (space == 0 || initial_esp == 0)
    {
        return false;
    }

    for (unsigned int address = USER_STACK_BOTTOM;
         address < USER_STACK_TOP;
         address += PAGE_SIZE)
    {
        if (!user_space_map_zeroed(space, address, PAGE_FLAGS_USER_RW))
        {
            return false;
        }
    }

    if (program_name == 0)
    {
        *initial_esp = USER_STACK_TOP - 16;
        return true;
    }

    char name[64];
    unsigned int length = 0;
    while (length < sizeof(name) - 1 && program_name[length] != '\0')
    {
        name[length] = program_name[length];
        length++;
    }
    name[length] = '\0';

    unsigned int name_va = USER_STACK_TOP - 128;
    unsigned int argv_va = USER_STACK_TOP - 32;
    unsigned int sp = USER_STACK_TOP - 40;

    if (!user_space_write(space, name_va, name, length + 1))
    {
        return false;
    }

    unsigned int argv[2];
    argv[0] = name_va;
    argv[1] = 0;
    if (!user_space_write(space, argv_va, argv, sizeof(argv)))
    {
        return false;
    }

    unsigned int frame[2];
    frame[0] = 1;
    frame[1] = argv_va;
    if (!user_space_write(space, sp, frame, sizeof(frame)))
    {
        return false;
    }

    *initial_esp = sp;
    return true;
}

bool user_space_brk(AddressSpace* space, unsigned int new_brk)
{
    if (space == 0 || space->destroyed)
    {
        return false;
    }

    unsigned int target = user_align_up(new_brk);
    if (target < space->brk_start)
    {
        target = space->brk_start;
    }
    if (target > space->brk_limit)
    {
        return false;
    }

    if (target > space->brk)
    {
        unsigned int address = space->brk;
        while (address < target)
        {
            if (!user_space_map_zeroed(space, address, PAGE_FLAGS_USER_RW))
            {
                while (address > space->brk)
                {
                    address -= PAGE_SIZE;
                    unsigned int physical =
                        user_space_unmap(space, address);
                    if (physical != 0)
                    {
                        free_page(physical);
                    }
                }
                return false;
            }
            address += PAGE_SIZE;
        }
    }
    else if (target < space->brk)
    {
        unsigned int address = target;
        while (address < space->brk)
        {
            unsigned int physical = user_space_unmap(space, address);
            if (physical != 0)
            {
                free_page(physical);
            }
            address += PAGE_SIZE;
        }
    }

    space->brk = target;
    return true;
}
