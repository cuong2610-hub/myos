#pragma once

// Console cursor shared by the kernel shell and user-mode output syscalls.
extern int console_cursor_x;
extern int console_cursor_y;

void console_put_char(char c, unsigned char color);
void console_write(const char* text, unsigned char color);
void console_write_buffer(const char* buffer, unsigned int size, unsigned char color);
