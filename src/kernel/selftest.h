#pragma once

bool run_selftest_suite(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* target
);
