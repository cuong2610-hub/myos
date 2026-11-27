#pragma once

extern int terminal_view_offset;

void terminal_save_live_screen();
void terminal_restore_live_screen();
void terminal_hide_cursor();
void terminal_show_cursor(int cursor_x, int cursor_y);
void terminal_save_scrollback_line();
unsigned char* terminal_history_line(int index);
void terminal_render_scrolled_view();
void terminal_scroll_view(int lines);

void clear_screen(volatile unsigned char* vga, int& cursor_x, int& cursor_y);
void scroll(volatile unsigned char* vga, int& cursor_x, int& cursor_y);
void put_char(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    char c,
    unsigned char color
);
void print(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* text,
    unsigned char color
);
void print_number(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    unsigned int value,
    unsigned char color
);
void print_hex(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    unsigned int value,
    unsigned char color
);
