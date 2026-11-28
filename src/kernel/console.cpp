#include "kernel/console.h"
#include "kernel/config.h"
#include "drivers/vga.h"

// ============================================================
// Shared console output
//
// The shell and Ring 3 programs both write through this cursor so user
// output scrolls normally and keeps the serial console in sync.
// ============================================================

int console_cursor_x = 0;
int console_cursor_y = 0;

static volatile unsigned char* console_vga =
    (volatile unsigned char*)0xB8000;

void console_put_char(char c, unsigned char color)
{
    put_char(console_vga, console_cursor_x, console_cursor_y, c, color);
}

void console_write(const char* text, unsigned char color)
{
    if (text == 0)
    {
        return;
    }
    for (unsigned int i = 0; text[i] != '\0'; i++)
    {
        console_put_char(text[i], color);
    }
}

void console_write_buffer(
    const char* buffer,
    unsigned int size,
    unsigned char color
)
{
    if (buffer == 0)
    {
        return;
    }
    for (unsigned int i = 0; i < size; i++)
    {
        console_put_char(buffer[i], color);
    }
}
