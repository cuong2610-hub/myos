#include "mm/pmm.h"
#include "arch/cpu.h"
#include "kernel/config.h"

// ============================================================
// Physical Memory Manager
// ============================================================




unsigned char* memory_bitmap()
{
    return __memory_bitmap_start;
}

void bitmap_set(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    bitmap[page / 8] |=
        1 << (page % 8);
}

void bitmap_clear(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    bitmap[page / 8] &=
        ~(1 << (page % 8));
}

bool bitmap_test(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    return (
        bitmap[page / 8] &
        (1 << (page % 8))
    ) != 0;
}

unsigned int total_memory_pages = 0;
unsigned int free_memory_pages = 0;

struct ReservedRange
{
    unsigned int start;
    unsigned int end;
};

ReservedRange reserved_ranges[32];
unsigned int reserved_range_count = 0;

void mark_memory_range_free(
    unsigned int start,
    unsigned int end
)
{
    if (end <= MEMORY_START)
    {
        return;
    }

    if (start < MEMORY_START)
    {
        start = MEMORY_START;
    }

    unsigned int first_page =
        (start + PAGE_SIZE - 1)
        / PAGE_SIZE;

    unsigned int last_page =
        end / PAGE_SIZE;

    if (first_page >= MAX_MEMORY_PAGES)
    {
        return;
    }

    if (last_page > MAX_MEMORY_PAGES)
    {
        last_page = MAX_MEMORY_PAGES;
    }

    for (
        unsigned int page = first_page;
        page < last_page;
        page++
    )
    {
        if (bitmap_test(page))
        {
            bitmap_clear(page);
            free_memory_pages++;
        }
    }
}

void mark_memory_range_used(
    unsigned int start,
    unsigned int end
)
{
    if (end <= MEMORY_START)
    {
        return;
    }

    if (start < MEMORY_START)
    {
        start = MEMORY_START;
    }

    unsigned int first_page = start / PAGE_SIZE;
    unsigned int last_page =
        end / PAGE_SIZE + (end % PAGE_SIZE != 0);

    if (last_page > MAX_MEMORY_PAGES)
    {
        last_page = MAX_MEMORY_PAGES;
    }

    for (unsigned int page = first_page; page < last_page; page++)
    {
        if (!bitmap_test(page))
        {
            bitmap_set(page);
            if (free_memory_pages > 0)
            {
                free_memory_pages--;
            }
        }
    }
}

// E820 data lives at fixed low-memory addresses, so GCC's array-bounds
// analysis flags every access even though the reads are valid.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
void init_memory_manager()
{
    unsigned char* bitmap =
        memory_bitmap();

    for (int i = 0; i < BITMAP_SIZE; i++)
    {
        bitmap[i] = 0xFF;
    }

    total_memory_pages = 0;
    free_memory_pages = 0;
    reserved_range_count = 0;

    unsigned short entry_count =
        *(volatile unsigned short*)
        E820_COUNT_ADDRESS;

    E820Entry* entries =
        (E820Entry*)E820_MAP_ADDRESS;

    for (
        unsigned int i = 0;
        i < entry_count && i < 32;
        i++
    )
    {
        E820Entry* entry =
            &entries[i];

        if (entry->base_high != 0)
        {
            continue;
        }

        unsigned int start =
            entry->base_low;

        unsigned int length =
            entry->length_low;

        unsigned int end;

        if (
            entry->length_high != 0 ||
            start + length < start
        )
        {
            end = 0xFFFFFFFF;
        }
        else
        {
            end = start + length;
        }

        if (end > MEMORY_START && entry->type == 1)
        {
            mark_memory_range_free(
                start,
                end
            );
        }
    }

    // Reserved E820 ranges take precedence over any overlapping usable range.
    for (unsigned int i = 0; i < entry_count && i < 32; i++)
    {
        E820Entry* entry = &entries[i];
        if (entry->type == 1 || entry->base_high != 0)
        {
            continue;
        }

        unsigned int start = entry->base_low;
        unsigned int length = entry->length_low;
        unsigned int end;
        if (entry->length_high != 0 || start + length < start)
        {
            end = 0xFFFFFFFF;
        }
        else
        {
            end = start + length;
        }

        if (reserved_range_count < 32 && end > MEMORY_START)
        {
            reserved_ranges[reserved_range_count].start =
                start < MEMORY_START ? MEMORY_START : start;
            reserved_ranges[reserved_range_count].end = end;
            reserved_range_count++;
        }

        mark_memory_range_used(start, end);
    }

    for (
        unsigned int page =
            MEMORY_START / PAGE_SIZE;

        page < MAX_MEMORY_PAGES;

        page++
    )
    {
        if (!bitmap_test(page))
        {
            total_memory_pages++;
        }
    }
}

#pragma GCC diagnostic pop

unsigned int alloc_page()
{
    unsigned int flags = irq_save();

    for (
        unsigned int page =
            MEMORY_START / PAGE_SIZE;

        page < MAX_MEMORY_PAGES;

        page++
    )
    {
        if (!bitmap_test(page))
        {
            bitmap_set(page);

            free_memory_pages--;

            irq_restore(flags);
            return page * PAGE_SIZE;
        }
    }

    irq_restore(flags);
    return 0;
}

void free_page(
    unsigned int address
)
{
    if (address < MEMORY_START)
    {
        return;
    }

    if (
        address % PAGE_SIZE != 0
    )
    {
        return;
    }

    unsigned int page =
        address / PAGE_SIZE;

    if (page >= MAX_MEMORY_PAGES)
    {
        return;
    }

    if (pmm_page_is_reserved(address))
    {
        return;
    }

    unsigned int flags = irq_save();
    if (bitmap_test(page))
    {
        bitmap_clear(page);
        free_memory_pages++;
    }
    irq_restore(flags);
}

bool pmm_page_is_reserved(unsigned int address)
{
    for (unsigned int i = 0; i < reserved_range_count; i++)
    {
        // Overlap, not containment: an unaligned range start marks its head
        // page used, so that page must stay reserved too.
        if (address < reserved_ranges[i].end &&
            address + PAGE_SIZE > reserved_ranges[i].start)
        {
            return true;
        }
    }
    return false;
}

unsigned int pmm_first_reserved_page()
{
    for (unsigned int i = 0; i < reserved_range_count; i++)
    {
        unsigned int page =
            (reserved_ranges[i].start + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        if (page < reserved_ranges[i].end)
        {
            return page;
        }
    }
    return 0;
}


