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

extern "C" unsigned int __bss_start;
extern "C" unsigned int __bss_end;
extern "C" unsigned char __memory_bitmap_start;
extern "C" unsigned int __usertext_start;
extern "C" unsigned int __usertext_end;
extern "C" unsigned int __userrodata_start;
extern "C" unsigned int __userrodata_end;
