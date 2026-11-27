#include "arch/idt.h"
#include "kernel/config.h"
#include "arch/cpu.h"
#include "drivers/vga.h"
#include "drivers/keyboard.h"
#include "drivers/serial.h"
#include "sched/task.h"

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
// Exception handler receives the normalized vector/error pair and saved ISR
// frame; CS at saved_esp[15] identifies a Ring 3 fault.
// ============================================================


extern "C" unsigned int exception_handler(
    unsigned int vector,
    unsigned int error_code,
    unsigned int saved_esp
)
{
    volatile unsigned char* vga = (volatile unsigned char*)0xB8000;
    unsigned int* frame = (unsigned int*)saved_esp;

    if ((frame[15] & 3) == 3)
    {
        serial_write("\r\n=== USER EXCEPTION ===\r\n");
        serial_write("Vector: ");
        serial_write_hex(vector);
        serial_write("  Error Code: ");
        serial_write_hex(error_code);
        serial_write("\r\n");
        if (vector == 14)
        {
            unsigned int cr2;
            asm volatile("mov %%cr2, %0" : "=r"(cr2));
            serial_write("CR2 (fault addr): ");
            serial_write_hex(cr2);
            serial_write("\r\n");
        }
        serial_write("EIP: ");
        serial_write_hex(frame[14]);
        serial_write("  CS: ");
        serial_write_hex(frame[15]);
        serial_write("  EFLAGS: ");
        serial_write_hex(frame[16]);
        serial_write("\r\nUser task terminated.\r\n");

        // Show a single-line notice on the bottom VGA row without wiping the shell.
        const char* notice = "User task faulted and was terminated.";
        for (int x = 0; x < VGA_WIDTH; x++)
        {
            int idx = ((VGA_HEIGHT - 1) * VGA_WIDTH + x) * 2;
            vga[idx] = ' ';
            vga[idx + 1] = COLOR_RED;
        }
        for (int x = 0; notice[x] != '\0' && x < VGA_WIDTH; x++)
        {
            int idx = ((VGA_HEIGHT - 1) * VGA_WIDTH + x) * 2;
            vga[idx] = (unsigned char)notice[x];
            vga[idx + 1] = COLOR_RED;
        }

        return terminate_current_user_task();
    }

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


