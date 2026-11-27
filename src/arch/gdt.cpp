#include "arch/gdt.h"
#include "kernel/config.h"

static GDTEntry runtime_gdt[6];
static GDTPointer runtime_gdt_pointer;
TSS32 tss;

void set_gdt_entry(
    int index,
    unsigned int base,
    unsigned int limit,
    unsigned char access,
    unsigned char granularity
)
{
    runtime_gdt[index].base_low = base & 0xFFFF;
    runtime_gdt[index].base_mid = (base >> 16) & 0xFF;
    runtime_gdt[index].base_high = (base >> 24) & 0xFF;

    runtime_gdt[index].limit_low = limit & 0xFFFF;
    runtime_gdt[index].granularity =
        ((limit >> 16) & 0x0F) |
        (granularity & 0xF0);

    runtime_gdt[index].access = access;
}

void init_gdt_tss()
{
    for (int i = 0; i < 6; i++)
    {
        runtime_gdt[i].limit_low = 0;
        runtime_gdt[i].base_low = 0;
        runtime_gdt[i].base_mid = 0;
        runtime_gdt[i].access = 0;
        runtime_gdt[i].granularity = 0;
        runtime_gdt[i].base_high = 0;
    }

    // Ring 0 code/data.
    set_gdt_entry(1, 0, 0xFFFFF, 0x9A, 0xC0);
    set_gdt_entry(2, 0, 0xFFFFF, 0x92, 0xC0);

    // Ring 3 code/data.
    set_gdt_entry(3, 0, 0xFFFFF, 0xFA, 0xC0);
    set_gdt_entry(4, 0, 0xFFFFF, 0xF2, 0xC0);

    // 32-bit available TSS.
    set_gdt_entry(
        5,
        (unsigned int)&tss,
        sizeof(TSS32) - 1,
        0x89,
        0x00
    );

    for (unsigned int* p = (unsigned int*)&tss;
         p < (unsigned int*)(&tss + 1);
         p++)
    {
        *p = 0;
    }

    tss.ss0 = 0x10;
    tss.esp0 = 0x98000;
    tss.iomap_base = sizeof(TSS32);

    runtime_gdt_pointer.limit = sizeof(runtime_gdt) - 1;
    runtime_gdt_pointer.base = (unsigned int)&runtime_gdt;

    asm volatile("lgdt %0" : : "m"(runtime_gdt_pointer));

    // Reload data segments. CS keeps the same selector value (0x08).
    asm volatile(
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        ::: "ax", "memory"
    );

    asm volatile("ltr %0" : : "r"((unsigned short)0x28));
}

void clear_bss()
{
    unsigned int* start = &__bss_start;
    unsigned int* end = &__bss_end;

    while (start < end)
    {
        *start = 0;
        start++;
    }
}


