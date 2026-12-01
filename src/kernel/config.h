#pragma once

#define MYOS_VERSION_STRING "v2.9.6"

#define VGA_WIDTH 80
#define VGA_HEIGHT 25

#define COLOR_WHITE  0x0F
#define COLOR_GREEN  0x0A
#define COLOR_YELLOW 0x0E
#define COLOR_RED    0x0C
#define COLOR_CYAN   0x0B

#define TERMINAL_SCROLLBACK_LINES 128
#define COMMAND_HISTORY_SIZE 16

#define PAGE_SIZE 4096

// Private user virtual window used by ELF processes. It starts above the
// kernel's 16 MiB identity map and below the recursive mapping at 0xFFC00000,
// and is backed by per-process page tables (PDE 8..15).
#define USER_BASE        0x02000000U
#define USER_LIMIT       0x04000000U
#define USER_STACK_TOP   USER_LIMIT
#define USER_STACK_PAGES 8U
#define USER_STACK_BOTTOM (USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE)
#define USER_PDE_FIRST   (USER_BASE >> 22)
#define USER_PDE_LAST    ((USER_LIMIT - 1U) >> 22)

#define MAX_PROCESS_FDS 8
#define MAX_TASK_NAME  32

// Initrd boot metadata passed by the bootloader at physical addresses.
#define INITRD_INFO_ADDR    0x0900
#define INITRD_PHYS_ADDR    0x110000
#define INITRD_MAX_SIZE     (0x200000 - 0x110000)

#define INITRD_INFO_MAGIC   0x494E5244U
#define INITRD_INFO_VERSION 1U
#define INITRD_FLAG_PRESENT   (1U << 0)
#define INITRD_FLAG_TOO_LARGE (1U << 1)

struct InitrdBootInfo
{
    unsigned int magic;
    unsigned int version;
    unsigned int phys_addr;
    unsigned int size;
    unsigned int max_size;
    unsigned int flags;
} __attribute__((packed));

extern "C" unsigned int __bss_start;
extern "C" unsigned int __bss_end;
extern "C" unsigned char __memory_bitmap_start[];
extern "C" unsigned int __usertext_start;
extern "C" unsigned int __usertext_end;
extern "C" unsigned int __userrodata_start;
extern "C" unsigned int __userrodata_end;
