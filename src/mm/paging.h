#pragma once

#include "kernel/config.h"

#define PAGE_DIRECTORY 0x00100000
#define PAGE_TABLE_0   0x00101000
#define HEAP_PAGE_TABLE 0x00105000
#define RECURSIVE_PAGE_TABLES 0xFFC00000
#define RECURSIVE_PAGE_DIRECTORY 0xFFFFF000
#define PAGE_TABLE_SCRATCH 0x013FF000

#define HEAP_START 0x01000000

#define PAGE_FLAGS_KERNEL 0x003
#define PAGE_FLAGS_MMIO   0x013
#define PAGE_FLAGS_USER 0x004
#define PAGE_FLAGS_USER_RO 0x005
#define PAGE_FLAGS_USER_RW 0x007

extern volatile bool paging_enabled;

void init_paging();
bool page_map(unsigned int virtual_address, unsigned int physical_address);
bool page_map_mmio(unsigned int virtual_address, unsigned int physical_address);
bool page_map_user_readonly(unsigned int virtual_address, unsigned int physical_address);
bool page_map_replace(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags,
    unsigned int* old_physical
);
bool page_is_present(unsigned int virtual_address);
unsigned int page_get_physical(unsigned int virtual_address);
unsigned int page_get_flags(unsigned int virtual_address);
void page_unmap(unsigned int virtual_address);

volatile unsigned int* page_directory_entries();
volatile unsigned int* page_table_entries(unsigned int directory_index);
bool map_page_scratch(unsigned int physical_address);
void unmap_page_scratch();
void sync_shared_kernel_pde(unsigned int directory_index, unsigned int entry);
