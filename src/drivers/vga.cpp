#include "drivers/vga.h"
#include "arch/cpu.h"
#include "kernel/config.h"
#include "drivers/serial.h"

// Terminal scrollback stores only lines that have left the 25-row VGA view.
// The live screen is saved while the user is viewing older output.
static volatile unsigned char* terminal_vga =
    (volatile unsigned char*)0xB8000;

static unsigned char terminal_scrollback[
    TERMINAL_SCROLLBACK_LINES][VGA_WIDTH * 2
] __attribute__((section(".bss")));

static int terminal_scrollback_count = 0;
static int terminal_scrollback_head = 0;
int terminal_view_offset = 0;
static unsigned char terminal_live_screen[VGA_WIDTH * VGA_HEIGHT * 2]
    __attribute__((section(".bss")));
static bool terminal_live_saved = false;

// ============================================================
// VGA
// ============================================================

void terminal_save_live_screen()
{
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT * 2; i++)
    {
        terminal_live_screen[i] = terminal_vga[i];
    }

    terminal_live_saved = true;
}

void terminal_restore_live_screen()
{
    if (!terminal_live_saved)
    {
        return;
    }

    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT * 2; i++)
    {
        terminal_vga[i] = terminal_live_screen[i];
    }

    terminal_live_saved = false;
}

void terminal_hide_cursor()
{
    outb(0x3D4, 0x0A);
    outb(0x3D5, 0x20);
}

void terminal_show_cursor(int cursor_x, int cursor_y)
{
    unsigned short position =
        (unsigned short)(cursor_y * VGA_WIDTH + cursor_x);

    outb(0x3D4, 0x0A);
    outb(0x3D5, 0x0F);
    outb(0x3D4, 0x0B);
    outb(0x3D5, 0x0F);

    outb(0x3D4, 0x0F);
    outb(0x3D5, position & 0xFF);
    outb(0x3D4, 0x0E);
    outb(0x3D5, (position >> 8) & 0xFF);
}

void terminal_save_scrollback_line()
{
    int source = 0;
    int slot = terminal_scrollback_head;

    for (int x = 0; x < VGA_WIDTH * 2; x++)
    {
        terminal_scrollback[slot][x] = terminal_vga[source + x];
    }

    terminal_scrollback_head =
        (terminal_scrollback_head + 1) % TERMINAL_SCROLLBACK_LINES;

    if (terminal_scrollback_count < TERMINAL_SCROLLBACK_LINES)
    {
        terminal_scrollback_count++;
    }
}

unsigned char* terminal_history_line(int index)
{
    int first =
        terminal_scrollback_head - terminal_scrollback_count;

    while (first < 0)
    {
        first += TERMINAL_SCROLLBACK_LINES;
    }

    int slot =
        (first + index) % TERMINAL_SCROLLBACK_LINES;

    return terminal_scrollback[slot];
}

void terminal_render_scrolled_view()
{
    if (terminal_scrollback_count <= 0)
    {
        terminal_view_offset = 0;
        return;
    }

    int total_lines =
        terminal_scrollback_count + VGA_HEIGHT;

    int end_line =
        total_lines - terminal_view_offset;

    int start_line =
        end_line - VGA_HEIGHT;

    if (start_line < 0)
    {
        start_line = 0;
    }

    for (int row = 0; row < VGA_HEIGHT; row++)
    {
        int full_line = start_line + row;

        if (full_line < terminal_scrollback_count)
        {
            unsigned char* source =
                terminal_history_line(full_line);

            for (int x = 0; x < VGA_WIDTH * 2; x++)
            {
                terminal_vga[row * VGA_WIDTH * 2 + x] = source[x];
            }
        }
        else
        {
            int live_row =
                full_line - terminal_scrollback_count;

            if (live_row < 0)
            {
                live_row = 0;
            }

            if (live_row >= VGA_HEIGHT)
            {
                live_row = VGA_HEIGHT - 1;
            }

            for (int x = 0; x < VGA_WIDTH * 2; x++)
            {
                terminal_vga[row * VGA_WIDTH * 2 + x] =
                    terminal_live_screen[live_row * VGA_WIDTH * 2 + x];
            }
        }
    }

    terminal_hide_cursor();
}

void terminal_scroll_view(int lines)
{
    if (lines > 0)
    {
        if (terminal_scrollback_count <= 0)
        {
            return;
        }

        if (terminal_view_offset == 0)
        {
            terminal_save_live_screen();
        }

        terminal_view_offset += lines;

        if (terminal_view_offset > terminal_scrollback_count)
        {
            terminal_view_offset = terminal_scrollback_count;
        }

        terminal_render_scrolled_view();
        return;
    }

    if (lines < 0)
    {
        terminal_view_offset += lines;

        if (terminal_view_offset <= 0)
        {
            terminal_view_offset = 0;
            terminal_restore_live_screen();
            return;
        }

        terminal_render_scrolled_view();
    }
}

void clear_screen(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y
)
{
    terminal_vga = vga;

    terminal_scrollback_count = 0;
    terminal_scrollback_head = 0;
    terminal_view_offset = 0;
    terminal_live_saved = false;

    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
    {
        vga[i * 2] = ' ';
        vga[i * 2 + 1] = COLOR_WHITE;
    }

    cursor_x = 0;
    cursor_y = 0;
}

void scroll(
    volatile unsigned char* vga,
    int&,
    int& cursor_y
)
{
    if (cursor_y < VGA_HEIGHT)
    {
        return;
    }

    terminal_vga = vga;

    // The top line is leaving the visible terminal, so keep it in scrollback.
    terminal_save_scrollback_line();

    for (int y = 0; y < VGA_HEIGHT - 1; y++)
    {
        for (int x = 0; x < VGA_WIDTH; x++)
        {
            int dst = (y * VGA_WIDTH + x) * 2;
            int src = ((y + 1) * VGA_WIDTH + x) * 2;

            vga[dst] = vga[src];
            vga[dst + 1] = vga[src + 1];
        }
    }

    for (int x = 0; x < VGA_WIDTH; x++)
    {
        int index =
            ((VGA_HEIGHT - 1) * VGA_WIDTH + x) * 2;

        vga[index] = ' ';
        vga[index + 1] = COLOR_WHITE;
    }

    cursor_y = VGA_HEIGHT - 1;
}

void put_char(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    char c,
    unsigned char color
)
{
    terminal_vga = vga;

    if (terminal_view_offset > 0)
    {
        terminal_view_offset = 0;
        terminal_restore_live_screen();
    }
    if (c == '\n')
    {
        serial_put_char('\r');
        serial_put_char('\n');

        cursor_x = 0;
        cursor_y++;

        scroll(vga, cursor_x, cursor_y);
        return;
    }

    if (c == '\b')
    {
        if (cursor_x > 0)
        {
            cursor_x--;
        }
        else if (cursor_y > 0)
        {
            cursor_y--;
            cursor_x = VGA_WIDTH - 1;
        }
        else
        {
            return;
        }

        int index =
            (cursor_y * VGA_WIDTH + cursor_x) * 2;

        vga[index] = ' ';
        vga[index + 1] = COLOR_WHITE;

        return;
    }

    if (cursor_x >= VGA_WIDTH)
    {
        cursor_x = 0;
        cursor_y++;
        scroll(vga, cursor_x, cursor_y);
    }

    if (c >= 0x20 || c == '\t')
    {
        serial_put_char(c);
    }

    int index =
        (cursor_y * VGA_WIDTH + cursor_x) * 2;

    vga[index] = c;
    vga[index + 1] = color;

    cursor_x++;

    if (cursor_x >= VGA_WIDTH)
    {
        cursor_x = 0;
        cursor_y++;

        scroll(vga, cursor_x, cursor_y);
    }
}

void print(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* text,
    unsigned char color
)
{
    for (int i = 0; text[i] != '\0'; i++)
    {
        put_char(
            vga,
            cursor_x,
            cursor_y,
            text[i],
            color
        );
    }
}


// ============================================================
// Number / Hex
// ============================================================

void print_number(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    unsigned int number,
    unsigned char color
)
{
    if (number == 0)
    {
        put_char(
            vga,
            cursor_x,
            cursor_y,
            '0',
            color
        );

        return;
    }

    char buffer[16];
    int length = 0;

    while (number > 0)
    {
        buffer[length] =
            '0' + (number % 10);

        number /= 10;
        length++;
    }

    for (
        int i = length - 1;
        i >= 0;
        i--
    )
    {
        put_char(
            vga,
            cursor_x,
            cursor_y,
            buffer[i],
            color
        );
    }
}

void print_hex(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    unsigned int value,
    unsigned char color
)
{
    static const char hex[] =
        "0123456789ABCDEF";

    print(
        vga,
        cursor_x,
        cursor_y,
        "0x",
        color
    );

    for (int i = 7; i >= 0; i--)
    {
        put_char(
            vga,
            cursor_x,
            cursor_y,
            hex[(value >> (i * 4)) & 0xF],
            color
        );
    }
}


