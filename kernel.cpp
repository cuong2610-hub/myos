#define VGA_WIDTH 80
#define VGA_HEIGHT 25

#define COLOR_WHITE  0x0F
#define COLOR_GREEN  0x0A
#define COLOR_YELLOW 0x0E
#define COLOR_RED    0x0C
#define COLOR_CYAN   0x0B

#define TERMINAL_SCROLLBACK_LINES 128
#define COMMAND_HISTORY_SIZE 16

// Terminal scrollback stores only lines that have left the 25-row VGA view.
// The live screen is saved while the user is viewing older output.
static volatile unsigned char* terminal_vga =
    (volatile unsigned char*)0xB8000;

static unsigned char terminal_scrollback[
    TERMINAL_SCROLLBACK_LINES][VGA_WIDTH * 2
] __attribute__((section(".bss")));

static int terminal_scrollback_count = 0;
static int terminal_scrollback_head = 0;
static int terminal_view_offset = 0;
static unsigned char terminal_live_screen[VGA_WIDTH * VGA_HEIGHT * 2]
    __attribute__((section(".bss")));
static bool terminal_live_saved = false;

extern "C" unsigned int __bss_start;
extern "C" unsigned int __bss_end;
extern "C" unsigned char __memory_bitmap_start;
extern "C" unsigned int __usertext_start;
extern "C" unsigned int __usertext_end;
extern "C" unsigned int __userrodata_start;
extern "C" unsigned int __userrodata_end;


// ============================================================
// GDT + TSS (Ring 0 / Ring 3)
// ============================================================

struct GDTEntry
{
    unsigned short limit_low;
    unsigned short base_low;
    unsigned char base_mid;
    unsigned char access;
    unsigned char granularity;
    unsigned char base_high;
} __attribute__((packed));

struct GDTPointer
{
    unsigned short limit;
    unsigned int base;
} __attribute__((packed));

struct TSS32
{
    unsigned int prev_tss;
    unsigned int esp0;
    unsigned int ss0;
    unsigned int esp1;
    unsigned int ss1;
    unsigned int esp2;
    unsigned int ss2;
    unsigned int cr3;
    unsigned int eip;
    unsigned int eflags;
    unsigned int eax;
    unsigned int ecx;
    unsigned int edx;
    unsigned int ebx;
    unsigned int esp;
    unsigned int ebp;
    unsigned int esi;
    unsigned int edi;
    unsigned int es;
    unsigned int cs;
    unsigned int ss;
    unsigned int ds;
    unsigned int fs;
    unsigned int gs;
    unsigned int ldt;
    unsigned short trap;
    unsigned short iomap_base;
} __attribute__((packed));

static GDTEntry runtime_gdt[6];
static GDTPointer runtime_gdt_pointer;
static TSS32 tss;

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

static void clear_bss()
{
    unsigned int* start = &__bss_start;
    unsigned int* end = &__bss_end;

    while (start < end)
    {
        *start = 0;
        start++;
    }
}

// ============================================================
// I/O
// ============================================================

static inline unsigned char inb(unsigned short port)
{
    unsigned char value;

    asm volatile(
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

static inline void outb(
    unsigned short port,
    unsigned char value
)
{
    asm volatile(
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

static inline unsigned int read_cr0()
{
    unsigned int value;

    asm volatile(
        "mov %%cr0, %0"
        : "=r"(value)
    );

    return value;
}

static inline unsigned int read_cr3()
{
    unsigned int value;

    asm volatile(
        "mov %%cr3, %0"
        : "=r"(value)
    );

    return value;
}

static inline void write_cr3(
    unsigned int value
)
{
    asm volatile(
        "mov %0, %%cr3"
        :
        : "r"(value)
        : "memory"
    );
}

static inline void invlpg(
    unsigned int address
)
{
    asm volatile(
        "invlpg (%0)"
        :
        : "r"(address)
        : "memory"
    );
}

// ============================================================
// Serial (COM1) debug console
// ============================================================

#define SERIAL_PORT 0x3F8

static bool serial_ready = false;

static inline bool serial_transmit_empty()
{
    return (inb(SERIAL_PORT + 5) & 0x20) != 0;
}

void init_serial()
{
    outb(SERIAL_PORT + 1, 0x00); // Disable UART interrupts.
    outb(SERIAL_PORT + 3, 0x80); // Enable DLAB.
    outb(SERIAL_PORT + 0, 0x01); // Divisor 1 -> 115200 baud.
    outb(SERIAL_PORT + 1, 0x00);
    outb(SERIAL_PORT + 3, 0x03); // 8 data bits, no parity, 1 stop bit.
    outb(SERIAL_PORT + 2, 0xC7); // Enable and clear FIFOs.
    outb(SERIAL_PORT + 4, 0x0B); // IRQs enabled, RTS/DSR set.

    // Loopback self-test: a missing UART must not hang the kernel.
    outb(SERIAL_PORT + 4, 0x1E);
    outb(SERIAL_PORT + 0, 0xAE);

    if (inb(SERIAL_PORT + 0) != 0xAE)
    {
        serial_ready = false;
        return;
    }

    outb(SERIAL_PORT + 4, 0x0F);
    serial_ready = true;
}

bool serial_is_ready()
{
    return serial_ready;
}

void serial_put_char(char c)
{
    if (!serial_ready)
    {
        return;
    }

    // Bounded wait so a stuck UART cannot lock up the kernel.
    for (unsigned int spin = 0; spin < 100000; spin++)
    {
        if (serial_transmit_empty())
        {
            outb(SERIAL_PORT, (unsigned char)c);
            return;
        }
    }
}

void serial_write(const char* text)
{
    for (int i = 0; text[i] != '\0'; i++)
    {
        serial_put_char(text[i]);
    }
}

void serial_write_hex(unsigned int value)
{
    static const char digits[] = "0123456789ABCDEF";

    serial_write("0x");

    for (int shift = 28; shift >= 0; shift -= 4)
    {
        serial_put_char(digits[(value >> shift) & 0xF]);
    }
}

void serial_write_dec(unsigned int value)
{
    char buffer[11];
    int index = 0;

    if (value == 0)
    {
        serial_put_char('0');
        return;
    }

    while (value > 0 && index < 10)
    {
        buffer[index++] = (char)('0' + (value % 10));
        value /= 10;
    }

    while (index > 0)
    {
        serial_put_char(buffer[--index]);
    }
}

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
    int& cursor_x,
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
// IDT
// ============================================================

struct IDTEntry
{
    unsigned short offset_low;
    unsigned short selector;
    unsigned char zero;
    unsigned char type_attr;
    unsigned short offset_high;
} __attribute__((packed));

struct IDTPointer
{
    unsigned short limit;
    unsigned int base;
} __attribute__((packed));

IDTEntry idt[256];
IDTPointer idt_pointer;

extern "C" void isr_exc_0();
extern "C" void isr_default();
extern "C" void isr_exc_1();
extern "C" void isr_exc_2();
extern "C" void isr_exc_3();
extern "C" void isr_exc_4();
extern "C" void isr_exc_5();
extern "C" void isr_exc_6();
extern "C" void isr_exc_7();
extern "C" void isr_exc_9();
extern "C" void isr_exc_15();
extern "C" void isr_exc_18();
extern "C" void isr_exc_19();
extern "C" void isr_exc_20();
extern "C" void isr_err_21();
extern "C" void isr_exc_22();
extern "C" void isr_exc_23();
extern "C" void isr_exc_24();
extern "C" void isr_exc_25();
extern "C" void isr_exc_26();
extern "C" void isr_exc_27();
extern "C" void isr_exc_28();
extern "C" void isr_err_29();
extern "C" void isr_err_30();
extern "C" void isr_exc_31();
extern "C" void isr_timer();
extern "C" void isr_keyboard();
extern "C" void isr_mouse();
extern "C" void isr_syscall();
extern "C" void isr_err_8();   // #DF
extern "C" void isr_err_10();  // #TS
extern "C" void isr_err_11();  // #NP
extern "C" void isr_err_12();  // #SS
extern "C" void isr_err_13();  // #GP
extern "C" void isr_err_14();  // #PF
extern "C" void isr_exc_16();  // #MF
extern "C" void isr_err_17();  // #AC
extern "C" void isr_err_29();  // #VC (SEV-ES)

void set_idt_gate(
    int number,
    unsigned int handler,
    unsigned short selector,
    unsigned char flags
)
{
    idt[number].offset_low =
        handler & 0xFFFF;

    idt[number].selector =
        selector;

    idt[number].zero = 0;

    idt[number].type_attr =
        flags;

    idt[number].offset_high =
        (handler >> 16) & 0xFFFF;
}

static inline void load_idt()
{
    asm volatile(
        "lidt %0"
        :
        : "m"(idt_pointer)
    );
}

// ============================================================
// PIT
// ============================================================

volatile unsigned int timer_ticks = 0;

#define PIT_FREQUENCY 1193182
#define TIMER_FREQUENCY 100

void init_pit()
{
    unsigned int divisor =
        PIT_FREQUENCY / TIMER_FREQUENCY;

    outb(0x43, 0x36);

    outb(
        0x40,
        divisor & 0xFF
    );

    outb(
        0x40,
        (divisor >> 8) & 0xFF
    );
}

// ============================================================
// Keyboard
// ============================================================

#define KEYBOARD_BUFFER_SIZE 256

#define KEY_NONE  0x00000000
#define KEY_UP    0x00000100
#define KEY_DOWN  0x00000101
#define KEY_LEFT  0x00000102
#define KEY_RIGHT 0x00000103
#define KEY_WHEEL_UP 0x00000104
#define KEY_WHEEL_DOWN 0x00000105

volatile int keyboard_buffer[KEYBOARD_BUFFER_SIZE];
volatile unsigned int keyboard_head = 0;
volatile unsigned int keyboard_tail = 0;
volatile bool shift_pressed = false;
volatile bool extended_scancode = false;

void keyboard_push(int key)
{
    unsigned int next =
        (keyboard_head + 1)
        % KEYBOARD_BUFFER_SIZE;

    if (next == keyboard_tail)
    {
        return;
    }

    keyboard_buffer[keyboard_head] = key;
    keyboard_head = next;
}

char scancode_to_ascii(
    unsigned char scancode
)
{
    static const char normal_table[] =
    {
        0, 27,

        '1', '2', '3', '4', '5',
        '6', '7', '8', '9', '0',

        '-', '=', '\b', '\t',

        'q', 'w', 'e', 'r', 't',
        'y', 'u', 'i', 'o', 'p',

        '[', ']', '\n',

        0,

        'a', 's', 'd', 'f', 'g',
        'h', 'j', 'k', 'l',

        ';', '\'', '`',

        0,

        '\\',

        'z', 'x', 'c', 'v', 'b',
        'n', 'm',

        ',', '.', '/',

        0,

        '*',
        0,
        ' '
    };

    static const char shift_table[] =
    {
        0, 27,

        '!', '@', '#', '$', '%',
        '^', '&', '*', '(', ')',

        '_', '+', '\b', '\t',

        'Q', 'W', 'E', 'R', 'T',
        'Y', 'U', 'I', 'O', 'P',

        '{', '}', '\n',

        0,

        'A', 'S', 'D', 'F', 'G',
        'H', 'J', 'K', 'L',

        ':', '"', '~',

        0,

        '|',

        'Z', 'X', 'C', 'V', 'B',
        'N', 'M',

        '<', '>', '?',

        0,

        '*',
        0,
        ' '
    };

    if (scancode >= sizeof(normal_table))
    {
        return 0;
    }

    if (shift_pressed)
    {
        return shift_table[scancode];
    }

    return normal_table[scancode];
}

// ============================================================
// PIC
// ============================================================

void pic_remap()
{
    outb(0x20, 0x11);
    outb(0xA0, 0x11);

    outb(0x21, 0x20);
    outb(0xA1, 0x28);

    outb(0x21, 0x04);
    outb(0xA1, 0x02);

    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    // Enable IRQ0, IRQ1 and the master cascade (IRQ2).
    outb(0x21, 0xF8);

    // Enable IRQ12 (PS/2 mouse) on the slave PIC.
    outb(0xA1, 0xEF);
}

// ============================================================
// Interrupt handler
// ============================================================

extern "C" void interrupt_handler()
{
    unsigned char scancode = inb(0x60);

    if (scancode == 0xE0)
    {
        extended_scancode = true;
        outb(0x20, 0x20);
        return;
    }

    if (extended_scancode)
    {
        extended_scancode = false;

        if (!(scancode & 0x80))
        {
            if (scancode == 0x48)
            {
                keyboard_push(KEY_UP);
            }
            else if (scancode == 0x50)
            {
                keyboard_push(KEY_DOWN);
            }
            else if (scancode == 0x4B)
            {
                keyboard_push(KEY_LEFT);
            }
            else if (scancode == 0x4D)
            {
                keyboard_push(KEY_RIGHT);
            }
        }

        outb(0x20, 0x20);
        return;
    }

    if (
        scancode == 0x2A ||
        scancode == 0x36
    )
    {
        shift_pressed = true;
    }
    else if (
        scancode == 0xAA ||
        scancode == 0xB6
    )
    {
        shift_pressed = false;
    }
    else if (!(scancode & 0x80))
    {
        char c = scancode_to_ascii(scancode);

        if (c != 0)
        {
            keyboard_push((int)c);
        }
    }

    outb(0x20, 0x20);
}

// ============================================================
// PS/2 mouse + wheel
// ============================================================

volatile int mouse_x = VGA_WIDTH / 2;
volatile int mouse_y = VGA_HEIGHT / 2;
volatile int mouse_wheel = 0;
volatile int mouse_wheel_delta = 0;
volatile unsigned char mouse_buttons = 0;
volatile bool mouse_present = false;
volatile bool mouse_wheel_supported = false;

static unsigned char mouse_packet[4];
static unsigned int mouse_packet_index = 0;
static unsigned int mouse_packet_size = 3;

bool mouse_wait_input()
{
    for (unsigned int i = 0; i < 100000; i++)
    {
        if ((inb(0x64) & 2) == 0)
        {
            return true;
        }
    }

    return false;
}

bool mouse_wait_output()
{
    for (unsigned int i = 0; i < 100000; i++)
    {
        if (inb(0x64) & 1)
        {
            return true;
        }
    }

    return false;
}

bool mouse_write(unsigned char value)
{
    if (!mouse_wait_input())
    {
        return false;
    }

    outb(0x64, 0xD4);

    if (!mouse_wait_input())
    {
        return false;
    }

    outb(0x60, value);

    return true;
}

bool mouse_read(unsigned char& value)
{
    if (!mouse_wait_output())
    {
        return false;
    }

    value = inb(0x60);
    return true;
}

bool mouse_command(unsigned char command, unsigned char& response)
{
    if (!mouse_write(command))
    {
        return false;
    }

    if (!mouse_read(response))
    {
        return false;
    }

    return response == 0xFA;
}

bool mouse_set_sample_rate(unsigned char rate)
{
    unsigned char ack = 0;

    if (!mouse_write(0xF3))
    {
        return false;
    }

    if (!mouse_read(ack) || ack != 0xFA)
    {
        return false;
    }

    if (!mouse_write(rate))
    {
        return false;
    }

    if (!mouse_read(ack) || ack != 0xFA)
    {
        return false;
    }

    return true;
}

void init_mouse()
{
    unsigned char response = 0;

    // Enable auxiliary PS/2 device.
    if (!mouse_wait_input())
    {
        return;
    }

    outb(0x64, 0xA8);

    // Read controller command byte.
    if (!mouse_wait_input())
    {
        return;
    }

    outb(0x64, 0x20);

    if (!mouse_read(response))
    {
        return;
    }

    // Enable keyboard IRQ1 and mouse IRQ12.
    // Keep i8042 translation enabled (bit 6) because the keyboard
    // driver uses the standard translated Set-1 scancodes.
    response |= 0x03;
    response |= 0x40;

    if (!mouse_wait_input())
    {
        return;
    }

    outb(0x64, 0x60);

    if (!mouse_wait_input())
    {
        return;
    }

    outb(0x60, response);

    // Drain any stale byte that may already be waiting in the
    // controller output buffer before enabling mouse streaming.
    for (int flush = 0; flush < 32; flush++)
    {
        if (!(inb(0x64) & 1))
        {
            break;
        }
        (void)inb(0x60);
    }

    // Reset mouse packet state.
    mouse_packet_index = 0;
    mouse_packet_size = 3;

    // Set defaults.
    unsigned char ack = 0;
    if (!mouse_command(0xF6, ack))
    {
        return;
    }

    // IntelliMouse magic sequence: 200, 100, 80 -> wheel mode.
    if (mouse_set_sample_rate(200) &&
        mouse_set_sample_rate(100) &&
        mouse_set_sample_rate(80))
    {
        // The IntelliMouse sample-rate sequence is the standard way to
        // switch a PS/2 mouse into wheel mode.
        if (mouse_command(0xF2, ack))
        {
            unsigned char device_id = 0;

            if (mouse_read(device_id))
            {
                // QEMU and many compatible PS/2 mice use ID 3 for
                // IntelliMouse wheel mode. Some controllers are less
                // strict about the returned ID, so a successful mode
                // switch is enough for our early kernel.
                mouse_packet_size = 4;
                mouse_wheel_supported = true;
            }
        }
    }

    // Enable streaming.
    if (!mouse_command(0xF4, ack))
    {
        return;
    }

    mouse_x = VGA_WIDTH / 2;
    mouse_y = VGA_HEIGHT / 2;
    mouse_wheel = 0;
    mouse_buttons = 0;
    mouse_present = true;
}

extern "C" void mouse_interrupt_handler()
{
    if (!(inb(0x64) & 1))
    {
        outb(0xA0, 0x20);
        outb(0x20, 0x20);
        return;
    }

    unsigned char data = inb(0x60);

    if (mouse_packet_index == 0 && !(data & 0x08))
    {
        outb(0xA0, 0x20);
        outb(0x20, 0x20);
        return;
    }

    mouse_packet[mouse_packet_index] = data;
    mouse_packet_index++;

    if (mouse_packet_index >= mouse_packet_size)
    {
        unsigned char flags = mouse_packet[0];

        int dx = (int)mouse_packet[1];
        int dy = (int)mouse_packet[2];

        if (flags & 0x10)
        {
            dx -= 256;
        }

        if (flags & 0x20)
        {
            dy -= 256;
        }

        mouse_x += dx;
        mouse_y -= dy;

        if (mouse_x < 0)
        {
            mouse_x = 0;
        }
        if (mouse_x >= VGA_WIDTH)
        {
            mouse_x = VGA_WIDTH - 1;
        }
        if (mouse_y < 0)
        {
            mouse_y = 0;
        }
        if (mouse_y >= VGA_HEIGHT)
        {
            mouse_y = VGA_HEIGHT - 1;
        }

        mouse_buttons = flags & 0x07;

        if (mouse_packet_size == 4)
        {
            int wheel = mouse_packet[3] & 0x0F;

            if (wheel & 0x08)
            {
                wheel -= 16;
            }

            // Invert mouse wheel direction.
            wheel = -wheel;

            mouse_wheel += wheel;
            mouse_wheel_delta += wheel;

            // Keep wheel events in the mouse state. Do not inject
            // them into the keyboard queue: doing so mixes two
            // independent input streams and can corrupt line editing.
        }

        mouse_packet_index = 0;
    }

    // EOI slave then master.
    outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

// Forward declarations for exception handler
void clear_screen(volatile unsigned char*, int&, int&);
void print(volatile unsigned char*, int&, int&, const char*, unsigned char);
void print_hex(volatile unsigned char*, int&, int&, unsigned int, unsigned char);
void print_number(volatile unsigned char*, int&, int&, unsigned int, unsigned char);

// ============================================================
// Exception handler receives the normalized vector/error pair and saved ISR
// frame; CS at saved_esp[15] identifies a Ring 3 fault.
// ============================================================

static unsigned int terminate_current_user_task();

extern "C" unsigned int exception_handler(
    unsigned int vector,
    unsigned int error_code,
    unsigned int saved_esp
)
{
    volatile unsigned char* vga = (volatile unsigned char*)0xB8000;
    int cursor_x = 0;
    int cursor_y = 0;

    // Print exception info
    clear_screen(vga, cursor_x, cursor_y);

    print(vga, cursor_x, cursor_y, "=== EXCEPTION ===\n", COLOR_RED);

    print(vga, cursor_x, cursor_y, "Vector: ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, vector, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    print(vga, cursor_x, cursor_y, "Error Code: ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, error_code, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    unsigned int* frame = (unsigned int*)saved_esp;
    if (vector == 14)  // Page Fault
    {
        unsigned int cr2;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        print(vga, cursor_x, cursor_y, "CR2 (fault addr): ", COLOR_WHITE);
        print_hex(vga, cursor_x, cursor_y, cr2, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        // Decode page fault error code
        print(vga, cursor_x, cursor_y, "PF flags: ", COLOR_WHITE);
        if (error_code & 1) print(vga, cursor_x, cursor_y, "P ", COLOR_YELLOW);
        if (error_code & 2) print(vga, cursor_x, cursor_y, "W/R ", COLOR_YELLOW);
        if (error_code & 4) print(vga, cursor_x, cursor_y, "U/S ", COLOR_YELLOW);
        if (error_code & 8) print(vga, cursor_x, cursor_y, "RSVD ", COLOR_YELLOW);
        if (error_code & 16) print(vga, cursor_x, cursor_y, "I/D ", COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
    }

    print(vga, cursor_x, cursor_y, "EIP: ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, frame[14], COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "  CS: ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, frame[15], COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "  EFLAGS: ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, frame[16], COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    if ((frame[15] & 3) == 3)
    {
        print(vga, cursor_x, cursor_y, "\nUser task terminated.\n", COLOR_RED);
        return terminate_current_user_task();
    }

    print(vga, cursor_x, cursor_y, "\nSystem halted.\n", COLOR_RED);

    asm volatile("cli");
    while (1) { asm volatile("hlt"); }
}

// ============================================================
// IDT initialization
// ============================================================

void init_idt()
{
    for (int i = 0; i < 256; i++)
    {
        set_idt_gate(
            i,
            (unsigned int)isr_default,
            0x08,
            0x8E
        );
    }

    static void (*const exception_stubs[32])() = {
        isr_exc_0, isr_exc_1, isr_exc_2, isr_exc_3,
        isr_exc_4, isr_exc_5, isr_exc_6, isr_exc_7,
        isr_err_8, isr_exc_9, isr_err_10, isr_err_11,
        isr_err_12, isr_err_13, isr_err_14, isr_exc_15,
        isr_exc_16, isr_err_17, isr_exc_18, isr_exc_19,
        isr_exc_20, isr_err_21, isr_exc_22, isr_exc_23,
        isr_exc_24, isr_exc_25, isr_exc_26, isr_exc_27,
        isr_exc_28, isr_err_29, isr_err_30, isr_exc_31
    };
    for (int i = 0; i < 32; i++)
    {
        set_idt_gate(i, (unsigned int)exception_stubs[i], 0x08, 0x8E);
    }

    // IRQ0
    set_idt_gate(
        32,
        (unsigned int)isr_timer,
        0x08,
        0x8E
    );

    // IRQ1
    set_idt_gate(
        33,
        (unsigned int)isr_keyboard,
        0x08,
        0x8E
    );

    // IRQ12 - PS/2 mouse
    set_idt_gate(
        44,
        (unsigned int)isr_mouse,
        0x08,
        0x8E
    );

    // INT 0x80 - user syscall gate (DPL 3).
    set_idt_gate(
        0x80,
        (unsigned int)isr_syscall,
        0x08,
        0xEE
    );

    idt_pointer.limit =
        sizeof(idt) - 1;

    idt_pointer.base =
        (unsigned int)&idt;

    load_idt();
}

// ============================================================
// Keyboard get
// ============================================================

bool keyboard_available()
{
    return keyboard_head != keyboard_tail;
}

int keyboard_get()
{
    while (1)
    {
        if (keyboard_available())
        {
            asm volatile("cli");

            int key =
                keyboard_buffer[keyboard_tail];

            keyboard_tail =
                (keyboard_tail + 1)
                % KEYBOARD_BUFFER_SIZE;

            asm volatile("sti");

            return key;
        }

        asm volatile("hlt");
    }
}

// ============================================================
// E820
// ============================================================

struct E820Entry
{
    unsigned int base_low;
    unsigned int base_high;

    unsigned int length_low;
    unsigned int length_high;

    unsigned int type;
    unsigned int acpi;
} __attribute__((packed));

#define E820_COUNT_ADDRESS 0x0500
#define E820_MAP_ADDRESS   0x0504

// ============================================================
// Physical Memory Manager
// ============================================================

#define PAGE_SIZE 4096

#define MAX_MEMORY_PAGES 1048576
#define BITMAP_SIZE 131072

#define MEMORY_START          0x00200000

unsigned char* memory_bitmap()
{
    return &__memory_bitmap_start;
}

void bitmap_set(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    bitmap[page / 8] |=
        1 << (page % 8);
}

void bitmap_clear(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    bitmap[page / 8] &=
        ~(1 << (page % 8));
}

bool bitmap_test(
    unsigned int page
)
{
    unsigned char* bitmap =
        memory_bitmap();

    return (
        bitmap[page / 8] &
        (1 << (page % 8))
    ) != 0;
}

unsigned int total_memory_pages = 0;
unsigned int free_memory_pages = 0;

void mark_memory_range_free(
    unsigned int start,
    unsigned int end
)
{
    if (end <= MEMORY_START)
    {
        return;
    }

    if (start < MEMORY_START)
    {
        start = MEMORY_START;
    }

    unsigned int first_page =
        (start + PAGE_SIZE - 1)
        / PAGE_SIZE;

    unsigned int last_page =
        end / PAGE_SIZE;

    if (first_page >= MAX_MEMORY_PAGES)
    {
        return;
    }

    if (last_page > MAX_MEMORY_PAGES)
    {
        last_page = MAX_MEMORY_PAGES;
    }

    for (
        unsigned int page = first_page;
        page < last_page;
        page++
    )
    {
        if (bitmap_test(page))
        {
            bitmap_clear(page);
            free_memory_pages++;
        }
    }
}

void mark_memory_range_used(
    unsigned int start,
    unsigned int end
)
{
    if (end <= MEMORY_START)
    {
        return;
    }

    if (start < MEMORY_START)
    {
        start = MEMORY_START;
    }

    if (start >= 0x100000000ULL)
    {
        return;
    }

    unsigned int first_page = start / PAGE_SIZE;
    unsigned int last_page =
        end / PAGE_SIZE + (end % PAGE_SIZE != 0);

    if (last_page > MAX_MEMORY_PAGES)
    {
        last_page = MAX_MEMORY_PAGES;
    }

    for (unsigned int page = first_page; page < last_page; page++)
    {
        if (!bitmap_test(page))
        {
            bitmap_set(page);
            if (free_memory_pages > 0)
            {
                free_memory_pages--;
            }
        }
    }
}

void init_memory_manager()
{
    unsigned char* bitmap =
        memory_bitmap();

    for (int i = 0; i < BITMAP_SIZE; i++)
    {
        bitmap[i] = 0xFF;
    }

    total_memory_pages = 0;
    free_memory_pages = 0;

    unsigned short entry_count =
        *(volatile unsigned short*)
        E820_COUNT_ADDRESS;

    E820Entry* entries =
        (E820Entry*)E820_MAP_ADDRESS;

    for (
        unsigned int i = 0;
        i < entry_count && i < 32;
        i++
    )
    {
        E820Entry* entry =
            &entries[i];

        if (entry->base_high != 0)
        {
            continue;
        }

        unsigned int start =
            entry->base_low;

        unsigned int length =
            entry->length_low;

        unsigned int end;

        if (
            entry->length_high != 0 ||
            start + length < start
        )
        {
            end = 0xFFFFFFFF;
        }
        else
        {
            end = start + length;
        }

        if (end > MEMORY_START && entry->type == 1)
        {
            mark_memory_range_free(
                start,
                end
            );
        }
    }

    // Reserved E820 ranges take precedence over any overlapping usable range.
    for (unsigned int i = 0; i < entry_count && i < 32; i++)
    {
        E820Entry* entry = &entries[i];
        if (entry->type == 1 || entry->base_high != 0)
        {
            continue;
        }

        unsigned int start = entry->base_low;
        unsigned int length = entry->length_low;
        unsigned int end;
        if (entry->length_high != 0 || start + length < start)
        {
            end = 0xFFFFFFFF;
        }
        else
        {
            end = start + length;
        }

        mark_memory_range_used(start, end);
    }

    for (
        unsigned int page =
            MEMORY_START / PAGE_SIZE;

        page < MAX_MEMORY_PAGES;

        page++
    )
    {
        if (!bitmap_test(page))
        {
            total_memory_pages++;
        }
    }
}

unsigned int alloc_page()
{
    for (
        unsigned int page =
            MEMORY_START / PAGE_SIZE;

        page < MAX_MEMORY_PAGES;

        page++
    )
    {
        if (!bitmap_test(page))
        {
            bitmap_set(page);

            free_memory_pages--;

            return page * PAGE_SIZE;
        }
    }

    return 0;
}

void free_page(
    unsigned int address
)
{
    if (address < MEMORY_START)
    {
        return;
    }

    if (
        address % PAGE_SIZE != 0
    )
    {
        return;
    }

    unsigned int page =
        address / PAGE_SIZE;

    if (page >= MAX_MEMORY_PAGES)
    {
        return;
    }

    if (bitmap_test(page))
    {
        bitmap_clear(page);
        free_memory_pages++;
    }
}

// ============================================================
// Paging
// ============================================================

#define PAGE_DIRECTORY 0x00100000
#define PAGE_TABLE_0   0x00101000
#define HEAP_PAGE_TABLE 0x00105000
#define RECURSIVE_PAGE_TABLES 0xFFC00000
#define RECURSIVE_PAGE_DIRECTORY 0xFFFFF000
#define PAGE_TABLE_SCRATCH 0x013FF000

#define HEAP_START 0x01000000

volatile bool paging_enabled = false;

void init_paging()
{
    volatile unsigned int* page_directory =
        (volatile unsigned int*)PAGE_DIRECTORY;

    volatile unsigned int* page_tables =
        (volatile unsigned int*)PAGE_TABLE_0;

    // Clear page directory
    for (int i = 0; i < 1024; i++)
    {
        page_directory[i] = 0;
    }

    // Identity map 0-16 MB (kernel mappings: no User bit)
    for (int table = 0; table < 4; table++)
    {
        volatile unsigned int* current_table =
            page_tables + table * 1024;

        for (int page = 0; page < 1024; page++)
        {
            unsigned int address =
                (table * 1024 + page)
                * PAGE_SIZE;

            current_table[page] =
                address | 0x003;  // Present|RW (no User bit)
        }

        page_directory[table] =
            ((unsigned int)current_table)
            | 0x003;  // Present|RW (no User bit)
    }

    // Heap page table for 16-20 MB (kernel mappings: no User bit)
    volatile unsigned int* heap_table =
        (volatile unsigned int*)HEAP_PAGE_TABLE;

    for (int i = 0; i < 1024; i++)
    {
        heap_table[i] = 0;
    }

    page_directory[4] =
        HEAP_PAGE_TABLE | 0x003;  // Present|RW (no User bit)

    // Reserve the final page-directory slot for recursive page-table access.
    page_directory[1023] = PAGE_DIRECTORY | 0x003;

    write_cr3(PAGE_DIRECTORY);

    unsigned int cr0 =
        read_cr0();

    cr0 |= 0x80010000; // paging + supervisor write protection

    asm volatile(
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );

    paging_enabled = true;
}

// ============================================================
// Page map / unmap
// ============================================================

// Kernel mapping flags (Present|RW, no User bit)
#define PAGE_FLAGS_KERNEL 0x003
#define PAGE_FLAGS_USER 0x004
#define PAGE_FLAGS_USER_RO 0x005
#define PAGE_FLAGS_USER_RW 0x007

static void page_map_flags(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
);
static unsigned int irq_save();
static void irq_restore(unsigned int flags);
static void sync_shared_kernel_pde(
    unsigned int directory_index,
    unsigned int entry
);

void page_map(
    unsigned int virtual_address,
    unsigned int physical_address
)
{
    page_map_flags(virtual_address, physical_address, PAGE_FLAGS_KERNEL);
}

void page_map_user_readonly(
    unsigned int virtual_address,
    unsigned int physical_address
)
{
    page_map_flags(virtual_address, physical_address, PAGE_FLAGS_USER_RO);
}

static volatile unsigned int* page_directory_entries()
{
    return (volatile unsigned int*)RECURSIVE_PAGE_DIRECTORY;
}

static volatile unsigned int* page_table_entries(unsigned int directory_index)
{
    return (volatile unsigned int*)(
        RECURSIVE_PAGE_TABLES + directory_index * PAGE_SIZE
    );
}

static void page_map_flags(
    unsigned int virtual_address,
    unsigned int physical_address,
    unsigned int flags
)
{
    unsigned int saved_flags = irq_save();
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023 || virtual_address == PAGE_TABLE_SCRATCH)
    {
        irq_restore(saved_flags);
        return;
    }

    volatile unsigned int* page_directory = page_directory_entries();
    unsigned int old_directory_entry = page_directory[directory_index];

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        unsigned int new_table =
            alloc_page();

        if (new_table == 0)
        {
            irq_restore(saved_flags);
            return;
        }

        page_directory[directory_index] = new_table |
            PAGE_FLAGS_KERNEL |
            ((flags & PAGE_FLAGS_USER) ? PAGE_FLAGS_USER : 0);
        unsigned int table_virtual_address =
            RECURSIVE_PAGE_TABLES + directory_index * PAGE_SIZE;
        invlpg(table_virtual_address);

        volatile unsigned int* table = page_table_entries(directory_index);

        for (int i = 0; i < 1024; i++)
        {
            table[i] = 0;
        }

    }
    else
    {
        page_directory[directory_index] |= PAGE_FLAGS_KERNEL;
        if (flags & PAGE_FLAGS_USER)
        {
            page_directory[directory_index] |= PAGE_FLAGS_USER;
        }
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    page_table[table_index] =
        (physical_address & 0xFFFFF000)
        | flags;

    invlpg(virtual_address);
    if (directory_index != 0 &&
        page_directory[directory_index] != old_directory_entry)
    {
        sync_shared_kernel_pde(
            directory_index,
            page_directory[directory_index]
        );
    }
    irq_restore(saved_flags);
}

static bool map_page_scratch(unsigned int physical_address)
{
    if ((physical_address & 0xFFF) != 0)
    {
        return false;
    }

    volatile unsigned int* table = page_table_entries(4);
    unsigned int index = (PAGE_TABLE_SCRATCH >> 12) & 0x3FF;
    if (table[index] & 1)
    {
        return false;
    }

    table[index] = physical_address | PAGE_FLAGS_KERNEL;
    invlpg(PAGE_TABLE_SCRATCH);
    return true;
}

static void unmap_page_scratch()
{
    volatile unsigned int* table = page_table_entries(4);
    unsigned int index = (PAGE_TABLE_SCRATCH >> 12) & 0x3FF;
    table[index] = 0;
    invlpg(PAGE_TABLE_SCRATCH);
}

bool page_is_present(
    unsigned int virtual_address
)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return false;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return false;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    return (
        page_table[table_index] & 1
    ) != 0;
}

unsigned int page_get_physical(
    unsigned int virtual_address
)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return 0;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return 0;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    if (!(page_table[table_index] & 1))
    {
        return 0;
    }

    return page_table[table_index]
        & 0xFFFFF000;
}

void page_unmap(
    unsigned int virtual_address
)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023 || virtual_address == PAGE_TABLE_SCRATCH)
    {
        return;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    page_table[table_index] = 0;

    invlpg(virtual_address);
}

// ============================================================
// Kernel heap
// ============================================================

#define HEAP_MAX_BLOCKS 256

struct HeapBlock
{
    unsigned int address;
    unsigned int pages;
    bool used;
};

HeapBlock heap_blocks[
    HEAP_MAX_BLOCKS
];

unsigned int heap_next_address =
    HEAP_START;

void init_heap()
{
    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        heap_blocks[i].address = 0;
        heap_blocks[i].pages = 0;
        heap_blocks[i].used = false;
    }

    heap_next_address =
        HEAP_START;
}

void* kmalloc(
    unsigned int size
)
{
    if (size == 0)
    {
        return 0;
    }

    unsigned int pages =
        (size + PAGE_SIZE - 1)
        / PAGE_SIZE;

    int slot = -1;

    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        if (!heap_blocks[i].used)
        {
            slot = i;
            break;
        }
    }

    if (slot == -1)
    {
        return 0;
    }

    unsigned int start =
        heap_next_address;

    if (start >= PAGE_TABLE_SCRATCH ||
        pages > (PAGE_TABLE_SCRATCH - start) / PAGE_SIZE)
    {
        return 0;
    }

    unsigned int allocated_pages = 0;

    for (
        unsigned int i = 0;
        i < pages;
        i++
    )
    {
        unsigned int physical =
            alloc_page();

        if (physical == 0)
        {
            for (
                unsigned int j = 0;
                j < allocated_pages;
                j++
            )
            {
                unsigned int virtual_address =
                    start + j * PAGE_SIZE;

                unsigned int old_physical =
                    page_get_physical(
                        virtual_address
                    );

                page_unmap(
                    virtual_address
                );

                if (old_physical != 0)
                {
                    free_page(old_physical);
                }
            }

            return 0;
        }

        page_map(
            start + i * PAGE_SIZE,
            physical
        );

        allocated_pages++;
    }

    heap_blocks[slot].address =
        start;

    heap_blocks[slot].pages =
        pages;

    heap_blocks[slot].used =
        true;

    heap_next_address +=
        pages * PAGE_SIZE;

    return (void*)start;
}

void kfree(
    void* pointer
)
{
    if (pointer == 0)
    {
        return;
    }

    unsigned int address =
        (unsigned int)pointer;

    for (int i = 0; i < HEAP_MAX_BLOCKS; i++)
    {
        if (
            heap_blocks[i].used &&
            heap_blocks[i].address == address
        )
        {
            unsigned int start =
                heap_blocks[i].address;

            unsigned int pages =
                heap_blocks[i].pages;

            for (
                unsigned int j = 0;
                j < pages;
                j++
            )
            {
                unsigned int virtual_address =
                    start + j * PAGE_SIZE;

                unsigned int physical =
                    page_get_physical(
                        virtual_address
                    );

                page_unmap(
                    virtual_address
                );

                if (physical != 0)
                {
                    free_page(physical);
                }
            }

            heap_blocks[i].used = false;
            heap_blocks[i].address = 0;
            heap_blocks[i].pages = 0;

            return;
        }
    }
}


// Scheduler state is defined later; these functions need the flag early.
extern volatile bool scheduler_enabled;

// ============================================================
// System calls + first Ring 3 user program
// ============================================================

static volatile int user_demo_x = 0;
static volatile int user_demo_y = 20;

void user_demo_put_char(char c)
{
    volatile unsigned char* vga =
        (volatile unsigned char*)0xB8000;

    int x = user_demo_x;
    int y = user_demo_y;

    if (c == '\n')
    {
        x = 0;
        y++;
    }
    else
    {
        int index = (y * VGA_WIDTH + x) * 2;
        vga[index] = c;
        vga[index + 1] = COLOR_CYAN;
        x++;

        if (x >= VGA_WIDTH)
        {
            x = 0;
            y++;
        }
    }

    if (y >= VGA_HEIGHT)
    {
        y = VGA_HEIGHT - 1;
    }

    user_demo_x = x;
    user_demo_y = y;
}

void user_demo_print(const char* text)
{
    if (text == 0)
    {
        return;
    }

    for (unsigned int i = 0; i < 256; i++)
    {
        char c = text[i];

        if (c == '\0')
        {
            break;
        }

        user_demo_put_char(c);
    }
}

extern "C" unsigned int dispatch_syscall(
    unsigned int saved_esp
);

extern "C" unsigned int syscall_handler(
    unsigned int saved_esp
)
{
    return dispatch_syscall(saved_esp);
}

static const char user_message[] __attribute__((section(".userrodata"))) =
    "Hello from Ring 3 user mode!\n";
static const char user_resumed_message[] __attribute__((section(".userrodata"))) =
    "Ring 3 task resumed.\n";

extern "C" void user_program() __attribute__((section(".usertext")));
extern "C" void user_program()
{
    const char* message = user_message;
    unsigned int syscall_result;

    while (*message)
    {
        asm volatile(
            "int $0x80"
            : "=a"(syscall_result)
            : "0"(1), "b"(*message)
            : "memory", "cc"
        );

        message++;
    }

    unsigned int pid = 0;

    asm volatile(
        "int $0x80"
        : "=a"(pid)
        : "0"(3)
        : "memory", "cc"
    );

    // Print PID manually without relying on libc.
    if (pid > 0)
    {
        char digits[12];
        int n = 0;

        digits[n++] = ' ';
        digits[n++] = 'P';
        digits[n++] = 'I';
        digits[n++] = 'D';
        digits[n++] = ':';
        digits[n++] = ' ';

        if (pid == 0)
        {
            digits[n++] = '0';
        }
        else
        {
            char temp[10];
            int t = 0;

            while (pid > 0)
            {
                temp[t++] = '0' + (pid % 10);
                pid /= 10;
            }

            while (t > 0)
            {
                digits[n++] = temp[--t];
            }
        }

        for (int i = 0; i < n; i++)
        {
            asm volatile(
                "int $0x80"
                : "=a"(syscall_result)
                : "0"(1), "b"(digits[i])
                : "memory", "cc"
            );
        }
    }

    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(1), "b"('\n')
        : "memory", "cc"
    );

    // Sleep through the scheduler, then exit the process. Both calls return
    // only if this task is later selected again.
    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(6), "b"(100)
        : "memory", "cc"
    );

    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(2), "b"(user_resumed_message)
        : "memory", "cc"
    );

    // Syscall 4 marks this task DEAD and restores another task frame.
    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(4)
        : "memory", "cc"
    );

    while (1)
    {
        asm volatile("hlt");
    }
}

// ============================================================
// Preemptive scheduler + context switching
// ============================================================

#define MAX_TASKS 16
#define TASK_STACK_SIZE 8192
#define TASK_STACK_WORDS (TASK_STACK_SIZE / sizeof(unsigned int))
#define USER_STACK_PAGES (TASK_STACK_SIZE / PAGE_SIZE)
#define TASK_PRIORITY_NORMAL 1
#define TASK_PRIORITY_IDLE 0
#define MAX_SLEEP_MS 2147483640U

enum TaskState
{
    TASK_UNUSED,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_DEAD
};

enum TaskMode
{
    TASK_MODE_KERNEL,
    TASK_MODE_USER
};

typedef void (*TaskFunction)();

// Every field below participates in scheduling, accounting, address-space
// ownership, stack setup, or ps output.
struct Task
{
    unsigned int pid;
    unsigned int ppid;
    const char* name;
    TaskState state;
    TaskMode mode;
    unsigned int priority;
    unsigned int cpu_ticks;
    unsigned int runtime_ms;
    unsigned int runs;
    unsigned int saved_esp;
    unsigned int kernel_stack_top;
    unsigned int user_stack_top;
    unsigned int address_space_cr3;
    unsigned int user_page_table;
    unsigned int user_stack_frames[USER_STACK_PAGES];
    unsigned int sleep_until;
    TaskFunction entry;
};

Task tasks[MAX_TASKS];

// Stacks are statically reserved in the shared, identity-mapped early kernel.
static unsigned int kernel_stacks[MAX_TASKS][TASK_STACK_WORDS]
    __attribute__((section(".bss")));
static unsigned int user_stacks[MAX_TASKS][TASK_STACK_WORDS]
    __attribute__((section(".bss"), aligned(4096)));

int current_task = 0;
unsigned int next_pid = 1;
volatile bool scheduler_enabled = false;
volatile unsigned int worker_counter = 0;

static inline unsigned int kernel_stack_top(int index)
{
    return (unsigned int)(kernel_stacks[index] + TASK_STACK_WORDS);
}

static inline unsigned int user_stack_top(int index)
{
    return (unsigned int)(user_stacks[index] + TASK_STACK_WORDS);
}

static void sync_shared_kernel_pde(
    unsigned int directory_index,
    unsigned int entry
)
{
    if (directory_index == 0 || directory_index >= 1023)
    {
        return;
    }

    unsigned int flags = irq_save();
    if (!map_page_scratch(PAGE_DIRECTORY))
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }
    ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[directory_index] = entry;
    unmap_page_scratch();

    for (int i = 0; i < MAX_TASKS; i++)
    {
        unsigned int cr3 = tasks[i].address_space_cr3;
        if (cr3 == 0)
        {
            continue;
        }
        if (!map_page_scratch(cr3))
        {
            asm volatile("cli");
            while (1) { asm volatile("hlt"); }
        }
        ((volatile unsigned int*)PAGE_TABLE_SCRATCH)[directory_index] = entry;
        unmap_page_scratch();
    }
    irq_restore(flags);
}

static void discard_unpublished_address_space(
    unsigned int cr3,
    unsigned int page_table,
    const unsigned int* stack_frames
)
{
    for (unsigned int i = 0; i < USER_STACK_PAGES; i++)
    {
        if (stack_frames[i] != 0)
        {
            free_page(stack_frames[i]);
        }
    }
    if (page_table != 0) free_page(page_table);
    if (cr3 != 0) free_page(cr3);
}

static bool create_user_address_space(int index)
{
    unsigned int flags = irq_save();
    if (index < 0 || index >= MAX_TASKS ||
        (read_cr3() & 0xFFFFF000) != PAGE_DIRECTORY)
    {
        irq_restore(flags);
        return false;
    }

    unsigned int cr3 = alloc_page();
    unsigned int user_table = alloc_page();
    unsigned int stack_frames[USER_STACK_PAGES] = {0};
    if (cr3 == 0 || user_table == 0)
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }

    for (unsigned int i = 0; i < USER_STACK_PAGES; i++)
    {
        stack_frames[i] = alloc_page();
        if (stack_frames[i] == 0)
        {
            discard_unpublished_address_space(cr3, user_table, stack_frames);
            irq_restore(flags);
            return false;
        }
        if (!map_page_scratch(stack_frames[i]))
        {
            discard_unpublished_address_space(cr3, user_table, stack_frames);
            irq_restore(flags);
            return false;
        }
        volatile unsigned int* contents =
            (volatile unsigned int*)PAGE_TABLE_SCRATCH;
        for (unsigned int word = 0; word < PAGE_SIZE / sizeof(unsigned int); word++)
        {
            contents[word] = 0;
        }
        unmap_page_scratch();
    }

    if (!map_page_scratch(cr3))
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }
    volatile unsigned int* new_directory =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    volatile unsigned int* kernel_directory = page_directory_entries();
    for (unsigned int i = 0; i < 1023; i++)
    {
        new_directory[i] = kernel_directory[i] & ~PAGE_FLAGS_USER;
    }
    new_directory[0] = user_table | PAGE_FLAGS_USER_RW;
    new_directory[1023] = cr3 | PAGE_FLAGS_KERNEL;
    unmap_page_scratch();

    if (!map_page_scratch(user_table))
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }
    volatile unsigned int* new_table =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    volatile unsigned int* kernel_table = page_table_entries(0);
    for (unsigned int i = 0; i < 1024; i++)
    {
        new_table[i] = kernel_table[i];
    }

    for (int task = 0; task < MAX_TASKS; task++)
    {
        unsigned int stack_page =
            (user_stack_top(task) - TASK_STACK_SIZE) >> 12;
        for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
        {
            new_table[stack_page + page] &= ~PAGE_FLAGS_USER;
        }
    }

    unsigned int stack_page =
        (user_stack_top(index) - TASK_STACK_SIZE) >> 12;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        new_table[stack_page + page] =
            stack_frames[page] | PAGE_FLAGS_USER_RW;
    }
    unmap_page_scratch();

    tasks[index].address_space_cr3 = cr3;
    tasks[index].user_page_table = user_table;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        tasks[index].user_stack_frames[page] = stack_frames[page];
    }
    irq_restore(flags);
    return true;
}

static void task_reset(int index)
{
    tasks[index].pid = 0;
    tasks[index].ppid = 0;
    tasks[index].name = 0;
    tasks[index].state = TASK_UNUSED;
    tasks[index].mode = TASK_MODE_KERNEL;
    tasks[index].priority = TASK_PRIORITY_NORMAL;
    tasks[index].cpu_ticks = 0;
    tasks[index].runtime_ms = 0;
    tasks[index].runs = 0;
    tasks[index].saved_esp = 0;
    tasks[index].kernel_stack_top = kernel_stack_top(index);
    tasks[index].user_stack_top = 0;
    tasks[index].address_space_cr3 = 0;
    tasks[index].user_page_table = 0;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        tasks[index].user_stack_frames[page] = 0;
    }
    tasks[index].sleep_until = 0;
    tasks[index].entry = 0;
}

static bool task_is_valid(int index)
{
    return index >= 0 && index < MAX_TASKS;
}

static unsigned int irq_save()
{
    unsigned int flags;
    asm volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(unsigned int flags)
{
    if (flags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }
}

static bool task_deadline_reached(unsigned int deadline)
{
    return (int)(timer_ticks - deadline) >= 0;
}

static void wake_sleeping_tasks()
{
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_SLEEPING &&
            task_deadline_reached(tasks[i].sleep_until))
        {
            tasks[i].state = TASK_READY;
            tasks[i].sleep_until = 0;
        }
    }
}

// Select the highest-priority READY task. Equal priorities are chosen in
// round-robin order starting after the interrupted task.
static int find_next_task()
{
    int best = -1;
    unsigned int best_priority = 0;

    for (int step = 1; step <= MAX_TASKS; step++)
    {
        int index = (current_task + step) % MAX_TASKS;
        if (tasks[index].state != TASK_READY)
        {
            continue;
        }

        if (best < 0 || tasks[index].priority > best_priority)
        {
            best = index;
            best_priority = tasks[index].priority;
        }
    }

    return best;
}

static bool create_user_address_space(int index);

static bool release_user_address_space(Task& task)
{
    unsigned int cr3 = task.address_space_cr3;
    if (cr3 == 0)
    {
        return true;
    }

    if ((read_cr3() & 0xFFFFF000) == cr3)
    {
        return false;
    }

    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        if (task.user_stack_frames[page] != 0)
        {
            free_page(task.user_stack_frames[page]);
            task.user_stack_frames[page] = 0;
        }
    }
    if (task.user_page_table != 0)
    {
        free_page(task.user_page_table);
        task.user_page_table = 0;
    }
    free_page(cr3);
    task.address_space_cr3 = 0;
    return true;
}

static unsigned int activate_next_task()
{
    int previous = current_task;
    int next = find_next_task();
    if (next < 0)
    {
        // init_tasks always creates the idle task. This fallback protects the
        // interrupt return path if task state is corrupted.
        next = 1;
    }

    current_task = next;
    tasks[current_task].state = TASK_RUNNING;
    tasks[current_task].runs++;
    tss.esp0 = tasks[current_task].kernel_stack_top;
    unsigned int next_cr3 = tasks[current_task].mode == TASK_MODE_USER
        ? tasks[current_task].address_space_cr3
        : PAGE_DIRECTORY;
    if (next_cr3 == 0)
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }
    if ((read_cr3() & 0xFFFFF000) != next_cr3)
    {
        write_cr3(next_cr3);
    }

    if (previous != next && task_is_valid(previous) &&
        tasks[previous].state == TASK_DEAD &&
        tasks[previous].mode == TASK_MODE_USER)
    {
        release_user_address_space(tasks[previous]);
    }
    return tasks[current_task].saved_esp;
}

static unsigned int terminate_current_user_task()
{
    if (!task_is_valid(current_task) ||
        tasks[current_task].mode != TASK_MODE_USER)
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }

    tasks[current_task].state = TASK_DEAD;
    tasks[current_task].entry = 0;
    tasks[current_task].saved_esp = 0;
    return activate_next_task();
}

// Save the complete ISR prefix supplied by assembly. The caller must already
// be in an interrupt gate, so IF is clear throughout state transitions.
static unsigned int schedule_from_current(
    unsigned int saved_esp,
    bool make_current_ready
)
{
    if (!task_is_valid(current_task))
    {
        return saved_esp;
    }

    Task& current = tasks[current_task];
    current.saved_esp = saved_esp;

    if (make_current_ready && current.state == TASK_RUNNING)
    {
        current.state = TASK_READY;
    }

    return activate_next_task();
}

// ------------------------------------------------------------
// Kernel task entries
// ------------------------------------------------------------

extern "C" void task_idle_entry()
{
    while (1)
    {
        asm volatile("hlt");
    }
}

extern "C" void task_worker_entry()
{
    while (1)
    {
        worker_counter++;
    }
}

extern "C" void task_bootstrap()
{
    TaskFunction entry = tasks[current_task].entry;
    if (entry != 0)
    {
        entry();
    }

    // A kernel entry that returns becomes DEAD through the same lifecycle
    // path as a user exit. It cannot return into the synthetic frame.
    unsigned int syscall_result;
    asm volatile("int $0x80" : "=a"(syscall_result) : "0"(4) : "memory", "cc");
    while (1)
    {
        asm volatile("hlt");
    }
}

// ------------------------------------------------------------
// Build an artificial interrupt frame for a new task.
//
// isr_timer expects, from ESP upward:
// GS, FS, ES, DS,
// EDI, ESI, EBP, old ESP, EBX, EDX, ECX, EAX,
// EIP, CS, EFLAGS
// ------------------------------------------------------------

static unsigned int create_kernel_context(int index)
{
    // isr_timer/isr_syscall restore this exact 15-word prefix with POPs and
    // IRETD. New kernel tasks begin in task_bootstrap on their own stack.
    unsigned int* frame = kernel_stacks[index] + TASK_STACK_WORDS - 15;
    unsigned int* sp = frame;
    *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = (unsigned int)task_bootstrap;
    *sp++ = 0x08;
    *sp++ = 0x202;
    return (unsigned int)frame;
}

static unsigned int create_user_context(int index, unsigned int entry)
{
    // Ring 3 frames append user ESP and SS after EFLAGS. IRETD consumes all
    // 17 words and the TSS supplies this task's kernel_stack_top on entry.
    unsigned int* frame = kernel_stacks[index] + TASK_STACK_WORDS - 17;
    unsigned int* sp = frame;
    *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = entry;
    *sp++ = 0x1B;
    *sp++ = 0x202;
    *sp++ = user_stack_top(index);
    *sp++ = 0x23;
    return (unsigned int)frame;
}

static int find_task_slot()
{
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_UNUSED || tasks[i].state == TASK_DEAD)
        {
            return i;
        }
    }
    return -1;
}

static unsigned int allocate_pid()
{
    if (next_pid == 0)
    {
        return 0;
    }
    unsigned int pid = next_pid;
    next_pid++;
    return pid;
}

static unsigned int task_create_kernel(const char* name, TaskFunction entry)
{
    if (entry == 0)
    {
        return 0;
    }

    unsigned int flags = irq_save();
    int slot = find_task_slot();
    unsigned int pid = allocate_pid();
    if (slot < 0 || pid == 0)
    {
        irq_restore(flags);
        return 0;
    }

    if (!release_user_address_space(tasks[slot]))
    {
        irq_restore(flags);
        return 0;
    }
    task_reset(slot);
    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].name = name;
    tasks[slot].state = TASK_READY;
    tasks[slot].mode = TASK_MODE_KERNEL;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].entry = entry;
    tasks[slot].saved_esp = create_kernel_context(slot);
    irq_restore(flags);
    return pid;
}

static unsigned int task_create_user(const char* name, unsigned int entry)
{
    unsigned int flags = irq_save();
    int slot = find_task_slot();
    unsigned int pid = allocate_pid();
    if (slot < 0 || pid == 0 || entry == 0)
    {
        irq_restore(flags);
        return 0;
    }

    if (!release_user_address_space(tasks[slot]))
    {
        irq_restore(flags);
        return 0;
    }
    task_reset(slot);
    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].name = name;
    tasks[slot].state = TASK_READY;
    tasks[slot].mode = TASK_MODE_USER;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].user_stack_top = user_stack_top(slot);
    tasks[slot].entry = (TaskFunction)entry;
    tasks[slot].saved_esp = create_user_context(slot, entry);

    // Keep the existing fixed virtual addresses for the embedded program.
    // Address-space creation clones these read-only pages and gives this task
    // private writable stack frames.
    for (unsigned int address = (unsigned int)&__usertext_start;
         address < (unsigned int)&__usertext_end;
         address += PAGE_SIZE)
    {
        page_map_user_readonly(address, address);
    }
    for (unsigned int address = (unsigned int)&__userrodata_start;
         address < (unsigned int)&__userrodata_end;
         address += PAGE_SIZE)
    {
        page_map_user_readonly(address, address);
    }
    if (!create_user_address_space(slot))
    {
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }
    irq_restore(flags);
    return pid;
}

void init_tasks()
{
    for (int i = 0; i < MAX_TASKS; i++)
    {
        task_reset(i);
    }

    current_task = 0;
    next_pid = 1;
    worker_counter = 0;

    tasks[0].pid = 0;
    tasks[0].ppid = 0;
    tasks[0].name = "kernel";
    tasks[0].state = TASK_RUNNING;
    tasks[0].mode = TASK_MODE_KERNEL;
    tasks[0].priority = TASK_PRIORITY_NORMAL;
    tasks[0].kernel_stack_top = 0x90000;
    tss.esp0 = tasks[0].kernel_stack_top;

    // PID 1 is a permanent low-priority idle task. It keeps a valid context
    // available when PID 0 sleeps and every ordinary task is blocked or dead.
    tasks[1].pid = allocate_pid();
    tasks[1].ppid = 0;
    tasks[1].name = "idle";
    tasks[1].state = TASK_READY;
    tasks[1].mode = TASK_MODE_KERNEL;
    tasks[1].priority = TASK_PRIORITY_IDLE;
    tasks[1].entry = task_idle_entry;
    tasks[1].saved_esp = create_kernel_context(1);

    task_create_kernel("task1", task_worker_entry);
    task_create_kernel("task2", task_worker_entry);
    task_create_kernel("task3", task_worker_entry);
}

// Called only from isr_timer. It saves the interrupted frame, performs tick
// accounting and wakeups, then returns the frame selected for normal IRETD.
extern "C" unsigned int timer_interrupt(unsigned int saved_esp)
{
    timer_ticks++;

    if (!scheduler_enabled || !task_is_valid(current_task))
    {
        outb(0x20, 0x20);
        return saved_esp;
    }

    wake_sleeping_tasks();
    if (tasks[current_task].state == TASK_RUNNING)
    {
        tasks[current_task].cpu_ticks++;
        tasks[current_task].runtime_ms += 10;
    }

    unsigned int next_esp = schedule_from_current(saved_esp, true);
    outb(0x20, 0x20);
    return next_esp;
}

static bool task_kill(unsigned int pid)
{
    unsigned int flags = irq_save();
    if (pid == 0 || pid == tasks[current_task].pid)
    {
        irq_restore(flags);
        return false;
    }

    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].pid == pid && tasks[i].state != TASK_UNUSED &&
            tasks[i].state != TASK_DEAD)
        {
            if (tasks[i].mode == TASK_MODE_USER &&
                !release_user_address_space(tasks[i]))
            {
                irq_restore(flags);
                return false;
            }
            tasks[i].state = TASK_DEAD;
            tasks[i].sleep_until = 0;
            tasks[i].entry = 0;
            tasks[i].saved_esp = 0;
            irq_restore(flags);
            return true;
        }
    }
    irq_restore(flags);
    return false;
}

static unsigned int page_get_flags(unsigned int virtual_address);

static bool user_pointer_is_mapped(unsigned int address)
{
    if (address < 0x10000 || address >= 0x01000000)
    {
        return false;
    }
    unsigned int directory_index = address >> 22;
    volatile unsigned int* page_directory = page_directory_entries();
    if (!(page_directory[directory_index] & 1) ||
        !(page_directory[directory_index] & PAGE_FLAGS_USER))
    {
        return false;
    }
    return page_is_present(address) &&
        (page_get_flags(address) & PAGE_FLAGS_USER);
}

static unsigned int page_get_flags(unsigned int virtual_address)
{
    unsigned int directory_index =
        virtual_address >> 22;

    unsigned int table_index =
        (virtual_address >> 12) & 0x3FF;

    if (directory_index == 1023)
    {
        return 0;
    }

    volatile unsigned int* page_directory = page_directory_entries();

    if (
        !(page_directory[directory_index] & 1)
    )
    {
        return 0;
    }

    volatile unsigned int* page_table = page_table_entries(directory_index);

    return page_table[table_index] & 0xFFF;
}

static bool user_string_is_valid(const char* str, unsigned int max_len)
{
    if (str == 0)
    {
        return false;
    }

    unsigned int addr = (unsigned int)str;
    for (unsigned int i = 0; i < max_len; i++)
    {
        unsigned int a = addr + i;
        if (a < addr)
        {
            return false;
        }
        if (!user_pointer_is_mapped(a))
        {
            return false;
        }
        if (((const char*)a)[0] == '\0')
        {
            return true;
        }
    }
    return false;
}

// INT 0x80 ABI: EAX=syscall number, EBX=first argument, EAX=result.
// 1 putchar, 2 print (bounded C string), 3 getpid, 4 exit,
// 5 yield, 6 sleep milliseconds. The returned value is the ISR frame to
// restore, allowing lifecycle syscalls to switch without C++ stack tricks.
extern "C" unsigned int dispatch_syscall(unsigned int saved_esp)
{
    unsigned int* frame = (unsigned int*)saved_esp;
    unsigned int syscall_number = frame[11];

    if (!task_is_valid(current_task))
    {
        frame[11] = 0xFFFFFFFF;
        return saved_esp;
    }

    if (syscall_number == 1)
    {
        user_demo_put_char((char)(frame[8] & 0xFF));
        frame[11] = 0;
        return saved_esp;
    }

    if (syscall_number == 2)
    {
        if (!user_string_is_valid((const char*)frame[8], 256))
        {
            frame[11] = 0xFFFFFFFF;
        }
        else
        {
            user_demo_print((const char*)frame[8]);
            frame[11] = 0;
        }
        return saved_esp;
    }

    if (syscall_number == 3)
    {
        frame[11] = tasks[current_task].pid;
        return saved_esp;
    }

    if (syscall_number == 4)
    {
        if (tasks[current_task].pid == 0)
        {
            frame[11] = 0xFFFFFFFF;
            return saved_esp;
        }
        tasks[current_task].state = TASK_DEAD;
        tasks[current_task].entry = 0;
        tasks[current_task].saved_esp = 0;
        return activate_next_task();
    }

    if (syscall_number == 5)
    {
        return schedule_from_current(saved_esp, true);
    }

    if (syscall_number == 6)
    {
        unsigned int milliseconds = frame[8];
        if (milliseconds > MAX_SLEEP_MS)
        {
            frame[11] = 0xFFFFFFFF;
            return saved_esp;
        }

        unsigned int sleep_ticks = (milliseconds + 9) / 10;
        if (sleep_ticks == 0)
        {
            return schedule_from_current(saved_esp, true);
        }

        tasks[current_task].sleep_until = timer_ticks + sleep_ticks;
        tasks[current_task].state = TASK_SLEEPING;
        return schedule_from_current(saved_esp, false);
    }

    frame[11] = 0xFFFFFFFF;
    return saved_esp;
}

static void task_yield()
{
    unsigned int syscall_result;
    asm volatile("int $0x80" : "=a"(syscall_result) : "0"(5) : "memory", "cc");
}

static void task_sleep(unsigned int milliseconds)
{
    unsigned int syscall_result;
    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(6), "b"(milliseconds)
        : "memory", "cc"
    );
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

// ============================================================
// String
// ============================================================

bool string_equal(
    const char* a,
    const char* b
)
{
    int i = 0;

    while (
        a[i] != '\0' &&
        b[i] != '\0'
    )
    {
        if (a[i] != b[i])
        {
            return false;
        }

        i++;
    }

    return a[i] == b[i];
}

bool string_starts_with(
    const char* text,
    const char* prefix
)
{
    int i = 0;

    while (prefix[i] != '\0')
    {
        if (text[i] != prefix[i])
        {
            return false;
        }

        i++;
    }

    return true;
}

bool parse_decimal_argument(
    const char* command,
    const char* prefix,
    unsigned int& value
)
{
    int index = 0;
    while (prefix[index] != '\0')
    {
        if (command[index] != prefix[index])
        {
            return false;
        }
        index++;
    }

    if (command[index] == '\0')
    {
        return false;
    }

    unsigned int result = 0;
    while (command[index] != '\0')
    {
        char c = command[index++];
        if (c < '0' || c > '9')
        {
            return false;
        }

        unsigned int digit = (unsigned int)(c - '0');
        if (result > (0xFFFFFFFFU - digit) / 10)
        {
            return false;
        }
        result = result * 10 + digit;
    }

    value = result;
    return true;
}

const char* task_state_name(TaskState state)
{
    if (state == TASK_READY) return "READY";
    if (state == TASK_RUNNING) return "RUNNING";
    if (state == TASK_SLEEPING) return "SLEEPING";
    if (state == TASK_DEAD) return "DEAD";
    return "UNUSED";
}

const char* task_mode_name(TaskMode mode)
{
    return mode == TASK_MODE_USER ? "USER" : "KERNEL";
}

// ============================================================
// Commands
// ============================================================

void run_command(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    if (string_equal(command, ""))
    {
        return;
    }

    if (string_equal(command, "help"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nAvailable commands:\n",
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  help   Show commands\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  clear  Clear screen\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  cls    Alias of clear\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  about  OS information\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ver    Kernel version\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ticks  Timer ticks\n",
            COLOR_WHITE
        );

        print(vga, cursor_x, cursor_y,
              "  uptime Time since boot\n", COLOR_WHITE);

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mem    Memory information\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  alloc  Allocate one page\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  heap   Test kmalloc/kfree\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  paging Show paging state\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  map    Test page mapping\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ps     Show tasks\n",
            COLOR_WHITE
        );

        print(vga, cursor_x, cursor_y,
              "  run    Create a kernel worker\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  kill N Stop a task by PID\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  sleep N Sleep this shell task in milliseconds\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  yield  Voluntarily yield the CPU\n", COLOR_WHITE);

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mouse  Mouse position/buttons/wheel\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  usertest Run Ring 3 syscall demo\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  echo   Print text\n",
            COLOR_WHITE
        );

        return;
    }

    if (
        string_equal(command, "clear") ||
        string_equal(command, "cls")
    )
    {
        clear_screen(
            vga,
            cursor_x,
            cursor_y
        );

        return;
    }

    if (string_equal(command, "about"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMyOS v2.7\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "C++ kernel in 32-bit Protected Mode.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "IDT + IRQ0 + IRQ1 + IRQ12 enabled.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "E820 + physical memory manager.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Paging + kernel heap enabled.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Preemptive scheduler + Ring 3 + PS/2 mouse ready.\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "ver"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMyOS kernel v2.7\n",
            COLOR_CYAN
        );

        return;
    }

    if (string_equal(command, "ticks"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nTimer ticks: ",
            COLOR_CYAN
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            timer_ticks,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "uptime"))
    {
        unsigned int ticks = timer_ticks;
        print(vga, cursor_x, cursor_y, "\nUptime: ", COLOR_CYAN);
        print_number(vga, cursor_x, cursor_y, ticks / 100, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, ".", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, (ticks / 10) % 10, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, " seconds\n", COLOR_WHITE);
        return;
    }

    if (string_equal(command, "mem"))
    {
        unsigned int total_mb =
            (total_memory_pages * 4)
            / 1024;

        unsigned int used_pages =
            total_memory_pages -
            free_memory_pages;

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMemory information\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Managed RAM : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            total_mb,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            " MB\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Used pages  : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            used_pages,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Free pages  : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            free_memory_pages,
            COLOR_GREEN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "alloc"))
    {
        unsigned int address =
            alloc_page();

        if (address == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "\nOut of memory.\n",
                COLOR_RED
            );

            return;
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nAllocated page at ",
            COLOR_GREEN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            address,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "heap"))
    {
        unsigned int before =
            free_memory_pages;

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nTesting kmalloc(100)...\n",
            COLOR_CYAN
        );

        void* block =
            kmalloc(100);

        if (block == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kmalloc failed.\n",
                COLOR_RED
            );

            return;
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "Address: ",
            COLOR_GREEN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            (unsigned int)block,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        if (free_memory_pages + 1 ==
            before)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "Allocation: OK\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "Allocation: ERROR\n",
                COLOR_RED
            );
        }

        kfree(block);

        if (free_memory_pages ==
            before)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kfree: OK\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kfree: ERROR\n",
                COLOR_RED
            );
        }

        return;
    }

    if (string_equal(command, "paging"))
    {
        unsigned int cr0 =
            read_cr0();

        unsigned int cr3 =
            read_cr3();

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nPaging state\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Enabled : ",
            COLOR_WHITE
        );

        if (cr0 & 0x80000000)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "YES\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "NO\n",
                COLOR_RED
            );
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "CR3     : ",
            COLOR_WHITE
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            cr3,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "map"))
    {
        unsigned int virtual_address =
            0x40000000;

        unsigned int physical =
            alloc_page();

        if (physical == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "\nNo free physical page.\n",
                COLOR_RED
            );

            return;
        }

        page_map(
            virtual_address,
            physical
        );

        if (!page_is_present(
                virtual_address))
        {
            free_page(physical);

            print(
                vga,
                cursor_x,
                cursor_y,
                "\nMapping failed.\n",
                COLOR_RED
            );

            return;
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMapped virtual ",
            COLOR_CYAN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            virtual_address,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            " -> physical ",
            COLOR_CYAN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            physical,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "run"))
    {
        unsigned int pid = task_create_kernel("worker", task_worker_entry);
        if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nNo task slot or PID available.\n", COLOR_RED);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "\nStarted worker PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        return;
    }

    if (string_starts_with(command, "kill "))
    {
        unsigned int pid = 0;
        if (!parse_decimal_argument(command, "kill ", pid))
        {
            print(vga, cursor_x, cursor_y,
                  "\nUsage: kill <pid>\n", COLOR_RED);
        }
        else if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nPID 0 is the kernel shell and cannot be killed.\n", COLOR_RED);
        }
        else if (task_kill(pid))
        {
            print(vga, cursor_x, cursor_y, "\nKilled PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        else
        {
            print(vga, cursor_x, cursor_y,
                  "\nTask is missing, already dead, or currently running.\n",
                  COLOR_RED);
        }
        return;
    }

    if (string_equal(command, "yield"))
    {
        task_yield();
        print(vga, cursor_x, cursor_y, "\nYielded.\n", COLOR_GREEN);
        return;
    }

    if (string_starts_with(command, "sleep "))
    {
        unsigned int milliseconds = 0;
        if (!parse_decimal_argument(command, "sleep ", milliseconds) ||
            milliseconds > MAX_SLEEP_MS)
        {
            print(vga, cursor_x, cursor_y,
                  "\nUsage: sleep <milliseconds> (0..2147483640)\n", COLOR_RED);
            return;
        }

        task_sleep(milliseconds);
        print(vga, cursor_x, cursor_y, "\nSleep complete.\n", COLOR_GREEN);
        return;
    }

    if (string_equal(command, "ps"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nPID PPID STATE    PRI TICKS RUNS MODE   NAME\n",
            COLOR_CYAN
        );

        for (int i = 0; i < MAX_TASKS; i++)
        {
            if (tasks[i].state != TASK_UNUSED)
            {
                print_number(
                    vga,
                    cursor_x,
                    cursor_y,
                    tasks[i].pid,
                    COLOR_YELLOW
                );

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print_number(vga, cursor_x, cursor_y, tasks[i].ppid,
                             COLOR_YELLOW);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print(vga, cursor_x, cursor_y, task_state_name(tasks[i].state),
                      tasks[i].state == TASK_RUNNING ? COLOR_GREEN : COLOR_WHITE);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print_number(vga, cursor_x, cursor_y, tasks[i].priority,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print_number(vga, cursor_x, cursor_y, tasks[i].cpu_ticks,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print_number(vga, cursor_x, cursor_y, tasks[i].runs,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print(vga, cursor_x, cursor_y, task_mode_name(tasks[i].mode),
                      tasks[i].mode == TASK_MODE_USER ? COLOR_CYAN : COLOR_WHITE);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    tasks[i].name,
                    COLOR_WHITE
                );

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "\n",
                    COLOR_WHITE
                );
            }
        }

        return;
    }

    if (string_equal(command, "mouse"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMouse state\n",
            COLOR_CYAN
        );

        print(vga, cursor_x, cursor_y, "Present : ", COLOR_WHITE);
        if (mouse_present)
        {
            print(vga, cursor_x, cursor_y, "YES\n", COLOR_GREEN);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "NO\n", COLOR_RED);
        }

        print(vga, cursor_x, cursor_y, "X       : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_x, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Y       : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_y, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Wheel mode: ", COLOR_WHITE);
        if (mouse_wheel_supported)
        {
            print(vga, cursor_x, cursor_y, "YES\n", COLOR_GREEN);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "NO\n", COLOR_RED);
        }

        print(vga, cursor_x, cursor_y, "Wheel   : ", COLOR_WHITE);
        if (mouse_wheel < 0)
        {
            put_char(vga, cursor_x, cursor_y, '-', COLOR_YELLOW);
            print_number(vga, cursor_x, cursor_y, (unsigned int)(-mouse_wheel), COLOR_YELLOW);
        }
        else
        {
            print_number(vga, cursor_x, cursor_y, (unsigned int)mouse_wheel, COLOR_YELLOW);
        }
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Buttons : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_buttons, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        return;
    }

    if (string_equal(command, "usertest"))
    {
        unsigned int pid = task_create_user(
            "usertest",
            (unsigned int)user_program
        );

        if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nUnable to create Ring 3 task.\n", COLOR_RED);
        }
        else
        {
            user_demo_x = 0;
            user_demo_y = 20;
            print(vga, cursor_x, cursor_y,
                  "\nRing 3 task scheduled, PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        return;
    }

    if (string_starts_with(
        command,
        "echo "
    ))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            command + 5,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    print(
        vga,
        cursor_x,
        cursor_y,
        "\nUnknown command: ",
        COLOR_RED
    );

    print(
        vga,
        cursor_x,
        cursor_y,
        command,
        COLOR_RED
    );

    print(
        vga,
        cursor_x,
        cursor_y,
        "\nType 'help' for available commands.\n",
        COLOR_WHITE
    );
}

// ============================================================
// Kernel entry
// ============================================================

extern "C" void _start()
{
    volatile unsigned char* vga =
        (volatile unsigned char*)0xB8000;

    int cursor_x = 0;
    int cursor_y = 0;

    asm volatile("cli");

    clear_bss();

    init_serial();

    // Initialize software state explicitly.
    // clear .bss for us, so do not depend on firmware RAM contents.
    timer_ticks = 0;
    keyboard_head = 0;
    keyboard_tail = 0;
    shift_pressed = false;
    extended_scancode = false;
    mouse_x = VGA_WIDTH / 2;
    mouse_y = VGA_HEIGHT / 2;
    mouse_wheel = 0;
    mouse_wheel_delta = 0;
    mouse_buttons = 0;
    mouse_present = false;
    mouse_wheel_supported = false;
    paging_enabled = false;
    scheduler_enabled = false;

    clear_screen(vga, cursor_x, cursor_y);

    print(
        vga,
        cursor_x,
        cursor_y,
        serial_is_ready()
            ? "Debug console: COM1 115200 8N1\n"
            : "Debug console: COM1 not detected\n",
        COLOR_WHITE
    );

    print(
        vga,
        cursor_x,
        cursor_y,
        "============================================\n",
        COLOR_GREEN
    );
    print(
        vga,
        cursor_x,
        cursor_y,
        "              MyOS v2.7\n",
        COLOR_GREEN
    );
    print(
        vga,
        cursor_x,
        cursor_y,
        "============================================\n",
        COLOR_GREEN
    );

    print(vga, cursor_x, cursor_y, "Boot: GDT/TSS...\n", COLOR_WHITE);
    init_gdt_tss();

    print(vga, cursor_x, cursor_y, "Boot: IDT...\n", COLOR_WHITE);
    init_idt();

    print(vga, cursor_x, cursor_y, "Boot: PIC...\n", COLOR_WHITE);
    pic_remap();

    print(vga, cursor_x, cursor_y, "Boot: PIT...\n", COLOR_WHITE);
    init_pit();

    print(vga, cursor_x, cursor_y, "Boot: mouse...\n", COLOR_WHITE);
    init_mouse();

    print(vga, cursor_x, cursor_y, "Boot: memory...\n", COLOR_WHITE);
    init_memory_manager();

    print(vga, cursor_x, cursor_y, "Boot: heap...\n", COLOR_WHITE);
    init_heap();

    print(vga, cursor_x, cursor_y, "Boot: paging...\n", COLOR_WHITE);
    init_paging();

    print(vga, cursor_x, cursor_y, "Boot: tasks...\n", COLOR_WHITE);
    init_tasks();

    print(vga, cursor_x, cursor_y, "\nKernel started successfully.\n", COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "IDT + IRQ0 + IRQ1 + IRQ12 enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "PIT timer: 100 Hz.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Physical memory manager enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Paging enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Kernel heap enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Preemptive scheduler + Ring 3 + mouse enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Type 'help' to see commands.\n\n", COLOR_WHITE);

    char command[128];
    char command_history[COMMAND_HISTORY_SIZE][128];
    int command_length = 0;
    int command_cursor = 0;
    int history_count = 0;
    int history_cursor = -1;
    int line_start_x = 0;
    int line_start_y = 0;

    for (int h = 0; h < COMMAND_HISTORY_SIZE; h++)
    {
        for (int i = 0; i < 128; i++)
        {
            command_history[h][i] = 0;
        }
    }

    for (int i = 0; i < 128; i++)
    {
        command[i] = 0;
    }

    print(vga, cursor_x, cursor_y, "> ", COLOR_YELLOW);
    line_start_x = cursor_x;
    line_start_y = cursor_y;

    // Keep shell input on one VGA row so cursor editing remains simple.
    const int max_command_length = 70;

    auto move_hardware_cursor = [&]()
    {
        unsigned short position =
            (unsigned short)(cursor_y * VGA_WIDTH + cursor_x);

        outb(0x3D4, 0x0F);
        outb(0x3D5, position & 0xFF);
        outb(0x3D4, 0x0E);
        outb(0x3D5, (position >> 8) & 0xFF);
    };

    auto redraw_command = [&]()
    {
        for (int i = 0; i < max_command_length; i++)
        {
            int index =
                (line_start_y * VGA_WIDTH + line_start_x + i) * 2;

            if (line_start_x + i < VGA_WIDTH)
            {
                if (i < command_length)
                {
                    vga[index] = command[i];
                }
                else
                {
                    vga[index] = ' ';
                }
                vga[index + 1] = COLOR_WHITE;
            }
        }

        cursor_x = line_start_x + command_cursor;
        cursor_y = line_start_y;
        move_hardware_cursor();
    };

    auto start_new_prompt = [&]()
    {
        print(vga, cursor_x, cursor_y, "> ", COLOR_YELLOW);
        line_start_x = cursor_x;
        line_start_y = cursor_y;
        command_length = 0;
        command_cursor = 0;
        history_cursor = -1;
        for (int i = 0; i < 128; i++)
        {
            command[i] = 0;
        }
        move_hardware_cursor();
    };

    move_hardware_cursor();

    scheduler_enabled = true;
    asm volatile("sti");

    while (1)
    {
        if (mouse_wheel_delta != 0)
        {
            asm volatile("cli");
            int wheel = mouse_wheel_delta;
            mouse_wheel_delta = 0;
            asm volatile("sti");

            if (wheel > 0)
            {
                for (int i = 0; i < wheel; i++)
                {
                    terminal_scroll_view(1);
                }
            }
            else
            {
                for (int i = 0; i < -wheel; i++)
                {
                    terminal_scroll_view(-1);
                }
            }

            if (terminal_view_offset == 0)
            {
                move_hardware_cursor();
            }

            continue;
        }

        if (!keyboard_available())
        {
            asm volatile("hlt");
            continue;
        }

        int key = keyboard_get();

        if (terminal_view_offset > 0)
        {
            terminal_view_offset = 0;
            terminal_restore_live_screen();
        }

        if (key == KEY_LEFT)
        {
            if (command_cursor > 0)
            {
                command_cursor--;
                cursor_x--;
                move_hardware_cursor();
            }
            continue;
        }

        if (key == KEY_RIGHT)
        {
            if (command_cursor < command_length)
            {
                command_cursor++;
                cursor_x++;
                move_hardware_cursor();
            }
            continue;
        }

        if (key == KEY_UP)
        {
            if (history_count > 0)
            {
                if (history_cursor < 0)
                {
                    history_cursor = history_count - 1;
                }
                else if (history_cursor > 0)
                {
                    history_cursor--;
                }

                int i = 0;
                while (i < 127 && command_history[history_cursor][i] != 0)
                {
                    command[i] = command_history[history_cursor][i];
                    i++;
                }

                command[i] = 0;
                command_length = i;
                command_cursor = command_length;
                redraw_command();
            }
            continue;
        }

        if (key == KEY_DOWN)
        {
            if (history_cursor >= 0)
            {
                if (history_cursor < history_count - 1)
                {
                    history_cursor++;

                    int i = 0;
                    while (i < 127 && command_history[history_cursor][i] != 0)
                    {
                        command[i] = command_history[history_cursor][i];
                        i++;
                    }

                    command[i] = 0;
                    command_length = i;
                    command_cursor = command_length;
                    redraw_command();
                }
                else
                {
                    history_cursor = -1;

                    for (int i = 0; i < 128; i++)
                    {
                        command[i] = 0;
                    }

                    command_length = 0;
                    command_cursor = 0;
                    redraw_command();
                }
            }
            continue;
        }

        char c = (char)key;

        if (c == '\n')
        {
            command[command_length] = '\0';

            if (command_length > 0)
            {
                bool duplicate = false;

                if (history_count > 0)
                {
                    duplicate = true;

                    for (int i = 0; i < 128; i++)
                    {
                        if (command_history[history_count - 1][i] != command[i])
                        {
                            duplicate = false;
                            break;
                        }

                        if (command[i] == 0)
                        {
                            break;
                        }
                    }
                }

                if (!duplicate)
                {
                    if (history_count < COMMAND_HISTORY_SIZE)
                    {
                        for (int i = 0; i < 128; i++)
                        {
                            command_history[history_count][i] = command[i];
                        }

                        history_count++;
                    }
                    else
                    {
                        for (int h = 1; h < COMMAND_HISTORY_SIZE; h++)
                        {
                            for (int i = 0; i < 128; i++)
                            {
                                command_history[h - 1][i] = command_history[h][i];
                            }
                        }

                        for (int i = 0; i < 128; i++)
                        {
                            command_history[COMMAND_HISTORY_SIZE - 1][i] = command[i];
                        }
                    }
                }

                history_cursor = -1;
            }

            cursor_x = line_start_x + command_length;
            cursor_y = line_start_y;

            run_command(
                vga,
                cursor_x,
                cursor_y,
                command
            );

            start_new_prompt();
            continue;
        }

        if (c == '\b')
        {
            if (command_cursor > 0)
            {
                history_cursor = -1;

                for (int i = command_cursor - 1; i < command_length; i++)
                {
                    command[i] = command[i + 1];
                }

                command_length--;
                command_cursor--;
                redraw_command();
            }

            continue;
        }

        if (c != '\t' && c >= 32 && c <= 126)
        {
            history_cursor = -1;

            if (command_length < max_command_length &&
                command_length < 127)
            {
                for (int i = command_length; i > command_cursor; i--)
                {
                    command[i] = command[i - 1];
                }

                command[command_cursor] = c;
                command_length++;
                command_cursor++;

                redraw_command();
            }
        }
    }

}
