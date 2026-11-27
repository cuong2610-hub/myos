#include "mm/heap.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "kernel/config.h"

// ============================================================
// Kernel heap
// ============================================================

#define HEAP_MAX_BLOCKS 256

struct HeapBlock
{
    unsigned int address;
    unsigned int pages;
    bool used;
};

HeapBlock heap_blocks[
    HEAP_MAX_BLOCKS
];

unsigned int heap_next_address =
    HEAP_START;

void init_heap()
{
    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        heap_blocks[i].address = 0;
        heap_blocks[i].pages = 0;
        heap_blocks[i].used = false;
    }

    heap_next_address =
        HEAP_START;
}

void* kmalloc(
    unsigned int size
)
{
    if (size == 0)
    {
        return 0;
    }

    unsigned int pages =
        (size + PAGE_SIZE - 1)
        / PAGE_SIZE;

    int slot = -1;

    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        if (!heap_blocks[i].used)
        {
            slot = i;
            break;
        }
    }

    if (slot == -1)
    {
        return 0;
    }

    unsigned int start =
        heap_next_address;

    if (start >= PAGE_TABLE_SCRATCH ||
        pages > (PAGE_TABLE_SCRATCH - start) / PAGE_SIZE)
    {
        return 0;
    }

    unsigned int allocated_pages = 0;

    for (
        unsigned int i = 0;
        i < pages;
        i++
    )
    {
        unsigned int physical =
            alloc_page();

        if (physical == 0)
        {
            for (
                unsigned int j = 0;
                j < allocated_pages;
                j++
            )
            {
                unsigned int virtual_address =
                    start + j * PAGE_SIZE;

                unsigned int old_physical =
                    page_get_physical(
                        virtual_address
                    );

                page_unmap(
                    virtual_address
                );

                if (old_physical != 0)
                {
                    free_page(old_physical);
                }
            }

            return 0;
        }

        page_map(
            start + i * PAGE_SIZE,
            physical
        );

        allocated_pages++;
    }

    heap_blocks[slot].address =
        start;

    heap_blocks[slot].pages =
        pages;

    heap_blocks[slot].used =
        true;

    heap_next_address +=
        pages * PAGE_SIZE;

    return (void*)start;
}

void kfree(
    void* pointer
)
{
    if (pointer == 0)
    {
        return;
    }

    unsigned int address =
        (unsigned int)pointer;

    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        if (
            heap_blocks[i].used &&
            heap_blocks[i].address == address
        )
        {
            unsigned int start =
                heap_blocks[i].address;

            unsigned int pages =
                heap_blocks[i].pages;

            for (
                unsigned int j = 0;
                j < pages;
                j++
            )
            {
                unsigned int virtual_address =
                    start + j * PAGE_SIZE;

                unsigned int physical =
                    page_get_physical(
                        virtual_address
                    );

                page_unmap(
                    virtual_address
                );

                if (physical != 0)
                {
                    free_page(physical);
                }
            }

            heap_blocks[i].used = false;
            heap_blocks[i].address = 0;
            heap_blocks[i].pages = 0;

            return;
        }
    }
}


