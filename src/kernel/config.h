#pragma once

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
extern "C" unsigned char __memory_bitmap_start;
extern "C" unsigned int __usertext_start;
extern "C" unsigned int __usertext_end;
extern "C" unsigned int __userrodata_start;
extern "C" unsigned int __userrodata_end;
