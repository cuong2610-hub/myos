#pragma once

#include "kernel/config.h"

// A user address space owns a private page directory. Multiple tasks (a
// process leader and its threads) may share one AddressSpace; `refs` counts
// the live tasks that still hold it.
struct AddressSpace
{
    unsigned int cr3;
    unsigned int refs;
    unsigned int brk_start;
    unsigned int brk;
    unsigned int brk_limit;
    unsigned int low_table;
    bool embedded;
    bool destroyed;
};

AddressSpace* user_space_create(bool embedded);
void user_space_add_ref(AddressSpace* space);
void user_space_release(AddressSpace* space);
void user_space_destroy(AddressSpace* space);

bool user_space_map(
    AddressSpace* space,
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
);
bool user_space_map_zeroed(
    AddressSpace* space,
    unsigned int virtual_address,
    unsigned int flags
);
unsigned int user_space_unmap(AddressSpace* space, unsigned int virtual_address);
bool user_space_is_mapped(AddressSpace* space, unsigned int virtual_address);
unsigned int user_space_get_physical(AddressSpace* space, unsigned int virtual_address);

bool user_space_write(
    AddressSpace* space,
    unsigned int virtual_address,
    const void* source,
    unsigned int size
);
bool user_space_setup_stack(
    AddressSpace* space,
    unsigned int* initial_esp,
    const char* program_name
);
bool user_space_brk(AddressSpace* space, unsigned int new_brk);

static inline unsigned int user_align_up(unsigned int value)
{
    return (value + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}
