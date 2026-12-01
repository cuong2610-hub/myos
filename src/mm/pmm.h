#pragma once

#include "kernel/config.h"

#define MAX_MEMORY_PAGES 1048576
#define BITMAP_SIZE 131072

#define MEMORY_START 0x00200000

#define E820_COUNT_ADDRESS 0x0500
#define E820_MAP_ADDRESS   0x0504

struct E820Entry
{
    unsigned int base_low;
    unsigned int base_high;

    unsigned int length_low;
    unsigned int length_high;

    unsigned int type;
    unsigned int acpi;
} __attribute__((packed));

extern unsigned int total_memory_pages;
extern unsigned int free_memory_pages;

unsigned char* memory_bitmap();
void bitmap_set(unsigned int page);
void bitmap_clear(unsigned int page);
bool bitmap_test(unsigned int page);
void mark_memory_range_free(unsigned int start, unsigned int end);
void mark_memory_range_used(unsigned int start, unsigned int end);
void init_memory_manager();
unsigned int alloc_page();
void free_page(unsigned int address);

// True when the address falls inside an E820-reserved range.
bool pmm_page_is_reserved(unsigned int address);

// First page inside a recorded reserved range, or 0 when there is none.
unsigned int pmm_first_reserved_page();
