#pragma once

void run_command(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
);
