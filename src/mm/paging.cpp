#include "mm/paging.h"
#include "mm/pmm.h"
#include "arch/cpu.h"
#include "sched/task.h"
#include "kernel/config.h"

// ============================================================
// Paging
// ============================================================



volatile bool paging_enabled = false;

void init_paging()
{
    volatile unsigned int* page_directory =
        (volatile unsigned int*)PAGE_DIRECTORY;

    volatile unsigned int* page_tables =
        (volatile unsigned int*)PAGE_TABLE_0;

    // Clear page directory
    for (int i = 0; i < 1024; i++)
    {
        page_directory[i] = 0;
    }

    // Identity map 0-16 MB (kernel mappings: no User bit)
    for (int table = 0; table < 4; table++)
    {
        volatile unsigned int* current_table =
            page_tables + table * 1024;

        for (int page = 0; page < 1024; page++)
        {
            unsigned int address =
                (table * 1024 + page)
                * PAGE_SIZE;

            current_table[page] =
                address | 0x003;  // Present|RW (no User bit)
        }

        page_directory[table] =
            ((unsigned int)current_table)
            | 0x003;  // Present|RW (no User bit)
    }

    // Heap page table for 16-20 MB (kernel mappings: no User bit)
    volatile unsigned int* heap_table =
        (volatile unsigned int*)HEAP_PAGE_TABLE;

    for (int i = 0; i < 1024; i++)
    {
        heap_table[i] = 0;
    }

    page_directory[4] =
        HEAP_PAGE_TABLE | 0x003;  // Present|RW (no User bit)

    // Reserve the final page-directory slot for recursive page-table access.
    page_directory[1023] = PAGE_DIRECTORY | 0x003;

    write_cr3(PAGE_DIRECTORY);

    unsigned int cr0 =
        read_cr0();

    cr0 |= 0x80010000; // paging + supervisor write protection

    asm volatile(
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );

    paging_enabled = true;
}

// ============================================================
// Page map / unmap
// ============================================================

// Kernel mapping flags (Present|RW, no User bit)

static bool page_map_flags(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
);

bool page_map(
    unsigned int virtual_address,
    unsigned int physical_address
)
{
    return page_map_flags(virtual_address, physical_address, PAGE_FLAGS_KERNEL);
}

bool page_map_mmio(
    unsigned int virtual_address,
    unsigned int physical_address
)
{
    return page_map_flags(virtual_address, physical_address, PAGE_FLAGS_MMIO);
}

bool page_map_user_readonly(
    unsigned int virtual_address,
    unsigned int physical_address
)
{
    return page_map_flags(virtual_address, physical_address, PAGE_FLAGS_USER_RO);
}

volatile unsigned int* page_directory_entries()
{
    return (volatile unsigned int*)RECURSIVE_PAGE_DIRECTORY;
}

volatile unsigned int* page_table_entries(unsigned int directory_index)
{
    return (volatile unsigned int*)(
        RECURSIVE_PAGE_TABLES + directory_index * PAGE_SIZE
    );
}

static bool page_map_flags_internal(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags,
    bool allow_replace,
    unsigned int* old_physical_out
)
{
    if (old_physical_out != 0)
    {
        *old_physical_out = 0;
    }

    unsigned int va_page = virtual_address & 0xFFFFF000;
    unsigned int pa_page = physical_address & 0xFFFFF000;

    unsigned int directory_index =
        va_page >> 22;

    unsigned int table_index =
        (va_page >> 12) & 0x3FF;

    if (directory_index == 1023 || va_page == PAGE_TABLE_SCRATCH)
    {
        return false;
    }

    unsigned int saved_flags = irq_save();
    volatile unsigned int* page_directory = page_directory_entries();
    unsigned int old_directory_entry = page_directory[directory_index];
    bool created_table = false;

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        unsigned int new_table =
            alloc_page();

        if (new_table == 0)
        {
            irq_restore(saved_flags);
            return false;
        }

        page_directory[directory_index] = new_table |
            PAGE_FLAGS_KERNEL |
            ((flags & PAGE_FLAGS_USER) ? PAGE_FLAGS_USER : 0);
        unsigned int table_virtual_address =
            RECURSIVE_PAGE_TABLES + directory_index * PAGE_SIZE;
        invlpg(table_virtual_address);

        volatile unsigned int* table = page_table_entries(directory_index);

        for (int i = 0; i < 1024; i++)
        {
            table[i] = 0;
        }
        created_table = true;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);
    unsigned int old_entry = page_table[table_index];

    if (!created_table && (old_entry & 1))
    {
        unsigned int existing_pa = old_entry & 0xFFFFF000;
        if (existing_pa != pa_page)
        {
            if (!allow_replace)
            {
                irq_restore(saved_flags);
                return false;
            }
            if (old_physical_out != 0)
            {
                *old_physical_out = existing_pa;
            }
        }
    }

    if (!created_table)
    {
        page_directory[directory_index] |= PAGE_FLAGS_KERNEL;
        if (flags & PAGE_FLAGS_USER)
        {
            page_directory[directory_index] |= PAGE_FLAGS_USER;
        }
    }

    page_table[table_index] =
        pa_page | (flags & 0xFFF);

    invlpg(va_page);
    if (directory_index != 0 &&
        page_directory[directory_index] != old_directory_entry)
    {
        sync_shared_kernel_pde(
            directory_index,
            page_directory[directory_index]
        );
    }
    irq_restore(saved_flags);
    return true;
}

static bool page_map_flags(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
)
{
    return page_map_flags_internal(
        virtual_address,
        physical_address,
        flags,
        false,
        0
    );
}

bool page_map_replace(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags,
    unsigned int* old_physical
)
{
    return page_map_flags_internal(
        virtual_address,
        physical_address,
        flags,
        true,
        old_physical
    );
}

bool map_page_scratch(unsigned int physical_address)
{
    if ((physical_address & 0xFFF) != 0)
    {
        return false;
    }

    volatile unsigned int* table = page_table_entries(4);
    unsigned int index = (PAGE_TABLE_SCRATCH >> 12) & 0x3FF;
    if (table[index] & 1)
    {
        return false;
    }

    table[index] = physical_address | PAGE_FLAGS_KERNEL;
    invlpg(PAGE_TABLE_SCRATCH);
    return true;
}

void unmap_page_scratch()
{
    volatile unsigned int* table = page_table_entries(4);
    unsigned int index = (PAGE_TABLE_SCRATCH >> 12) & 0x3FF;
    table[index] = 0;
    invlpg(PAGE_TABLE_SCRATCH);
}

bool page_is_present(
    unsigned int virtual_address
)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return false;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return false;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    return (
        page_table[table_index] & 1
    ) != 0;
}

unsigned int page_get_physical(
    unsigned int virtual_address
)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return 0;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return 0;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    if (!(page_table[table_index] & 1))
    {
        return 0;
    }

    return page_table[table_index]
        & 0xFFFFF000;
}

void page_unmap(
    unsigned int virtual_address
)
{
    unsigned int va_page = virtual_address & 0xFFFFF000;
    unsigned int directory_index =
        va_page >> 22;

    unsigned int table_index =
        (va_page >> 12) & 0x3FF;

    if (directory_index == 1023 || va_page == PAGE_TABLE_SCRATCH)
    {
        return;
    }

    unsigned int saved_flags = irq_save();
    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        irq_restore(saved_flags);
        return;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    if (page_table[table_index] & 1)
    {
        page_table[table_index] = 0;
        invlpg(va_page);
    }

    // Reclaim empty dynamically allocated page tables outside the static
    // early identity-mapped (PDE 0..3) and heap (PDE 4) tables.
    if (directory_index >= 5 &&
        directory_index < 1023 &&
        (read_cr3() & 0xFFFFF000) == PAGE_DIRECTORY)
    {
        bool empty = true;
        for (int i = 0; i < 1024; i++)
        {
            if (page_table[i] & 1)
            {
                empty = false;
                break;
            }
        }

        if (empty)
        {
            unsigned int table_phys =
                page_directory[directory_index] & 0xFFFFF000;
            page_directory[directory_index] = 0;
            sync_shared_kernel_pde(directory_index, 0);
            invlpg(RECURSIVE_PAGE_TABLES + directory_index * PAGE_SIZE);
            free_page(table_phys);
        }
    }

    irq_restore(saved_flags);
}


void sync_shared_kernel_pde(
    unsigned int directory_index,
    unsigned int entry
)
{
    if (directory_index == 0 || directory_index >= 1023)
    {
        return;
    }

    unsigned int flags = irq_save();
    if (!map_page_scratch(PAGE_DIRECTORY))
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }
    ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[directory_index] = entry;
    unmap_page_scratch();

    unsigned int user_entry = (entry == 0) ? 0 : (entry & ~PAGE_FLAGS_USER);
    for (int i = 0; i < MAX_TASKS; i++)
    {
        AddressSpace* space = tasks[i].space;
        if (space == 0 || space->destroyed || space->cr3 == 0)
        {
            continue;
        }

        bool seen = false;
        for (int j = 0; j < i; j++)
        {
            if (tasks[j].space == space)
            {
                seen = true;
                break;
            }
        }
        if (seen)
        {
            continue;
        }

        if (!map_page_scratch(space->cr3))
        {
            asm volatile("cli");
            while (1) { asm volatile("hlt"); }
        }
        ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[directory_index] = user_entry;
        unmap_page_scratch();
    }
    irq_restore(flags);
}


unsigned int page_get_flags(unsigned int virtual_address)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return 0;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return 0;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    return page_table[table_index] & 0xFFF;
}

