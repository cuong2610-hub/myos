#include "mm/heap.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "arch/cpu.h"
#include "kernel/config.h"

// ============================================================
// Kernel heap (first-fit page-granular allocator)
// ============================================================

#define HEAP_TOTAL_PAGES ((PAGE_TABLE_SCRATCH - HEAP_START) / PAGE_SIZE)
#define HEAP_CONT_PAGE   0xFFFF

// 0 = free page; 1..HEAP_TOTAL_PAGES = block head length; HEAP_CONT_PAGE = tail.
static unsigned short heap_page_run[HEAP_TOTAL_PAGES];

void init_heap()
{
    unsigned int flags = irq_save();
    for (unsigned int i = 0; i < HEAP_TOTAL_PAGES; i++)
    {
        heap_page_run[i] = 0;
    }
    irq_restore(flags);
}

static int heap_find_free_run(unsigned int pages)
{
    unsigned int run = 0;
    for (unsigned int i = 0; i < HEAP_TOTAL_PAGES; i++)
    {
        if (heap_page_run[i] == 0)
        {
            run++;
            if (run == pages)
            {
                return (int)(i + 1 - pages);
            }
        }
        else
        {
            run = 0;
        }
    }
    return -1;
}

void* kmalloc(unsigned int size)
{
    if (size == 0)
    {
        return 0;
    }

    // Overflow-safe round up to pages for any non-zero 32-bit size.
    unsigned int pages = (size - 1) / PAGE_SIZE + 1;
    if (pages > HEAP_TOTAL_PAGES)
    {
        return 0;
    }

    unsigned int flags = irq_save();

    int start_page = heap_find_free_run(pages);
    if (start_page < 0)
    {
        irq_restore(flags);
        return 0;
    }

    unsigned int start = HEAP_START + (unsigned int)start_page * PAGE_SIZE;
    unsigned int allocated_pages = 0;

    for (unsigned int i = 0; i < pages; i++)
    {
        unsigned int physical = alloc_page();
        if (physical == 0 || !page_map(start + i * PAGE_SIZE, physical))
        {
            if (physical != 0)
            {
                free_page(physical);
            }

            for (unsigned int j = 0; j < allocated_pages; j++)
            {
                unsigned int va = start + j * PAGE_SIZE;
                unsigned int old_physical = page_get_physical(va);
                page_unmap(va);
                if (old_physical != 0)
                {
                    free_page(old_physical);
                }
            }

            irq_restore(flags);
            return 0;
        }

        allocated_pages++;
    }

    heap_page_run[start_page] = (unsigned short)pages;
    for (unsigned int i = 1; i < pages; i++)
    {
        heap_page_run[(unsigned int)start_page + i] = HEAP_CONT_PAGE;
    }

    irq_restore(flags);
    return (void*)start;
}

void kfree(void* pointer)
{
    if (pointer == 0)
    {
        return;
    }

    unsigned int address = (unsigned int)pointer;
    if (address < HEAP_START || address >= PAGE_TABLE_SCRATCH)
    {
        return;
    }

    if ((address & (PAGE_SIZE - 1)) != 0)
    {
        return;
    }

    unsigned int start_page = (address - HEAP_START) / PAGE_SIZE;

    unsigned int flags = irq_save();
    unsigned short pages = heap_page_run[start_page];
    if (pages == 0 ||
        pages == HEAP_CONT_PAGE ||
        start_page + pages > HEAP_TOTAL_PAGES)
    {
        irq_restore(flags);
        return;
    }

    for (unsigned int j = 0; j < pages; j++)
    {
        heap_page_run[start_page + j] = 0;

        unsigned int va = address + j * PAGE_SIZE;
        unsigned int physical = page_get_physical(va);
        page_unmap(va);
        if (physical != 0)
        {
            free_page(physical);
        }
    }

    irq_restore(flags);
}

unsigned int heap_used_pages()
{
    unsigned int flags = irq_save();
    unsigned int used = 0;
    for (unsigned int i = 0; i < HEAP_TOTAL_PAGES; i++)
    {
        if (heap_page_run[i] != 0)
        {
            used++;
        }
    }
    irq_restore(flags);
    return used;
}

unsigned int heap_free_pages()
{
    return HEAP_TOTAL_PAGES - heap_used_pages();
}


