#include "kernel/config.h"
#include "arch/cpu.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "drivers/serial.h"
#include "drivers/vga.h"
#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "drivers/mouse.h"
#include "mm/pmm.h"
#include "mm/heap.h"
#include "mm/paging.h"
#include "sched/task.h"
#include "fs/initrd.h"
#include "fs/fat.h"
#include "fs/vfs.h"
#include "kernel/shell.h"
#include "kernel/console.h"

// ============================================================
// Kernel entry
// ============================================================

extern "C" void _start()
{
    volatile unsigned char* vga =
        (volatile unsigned char*)0xB8000;

    int& cursor_x = console_cursor_x;
    int& cursor_y = console_cursor_y;

    asm volatile("cli");

    clear_bss();

    init_serial();

    // Initialize software state explicitly.
    // clear .bss for us, so do not depend on firmware RAM contents.
    timer_ticks = 0;
    keyboard_head = 0;
    keyboard_tail = 0;
    keyboard_dropped = 0;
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
        "              MyOS v3.0.0\n",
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

    print(vga, cursor_x, cursor_y, "Boot: initrd & VFS...\n", COLOR_WHITE);
    bool initrd_ok = init_initrd_vfs();

    print(vga, cursor_x, cursor_y, "Boot: ATA & FAT...\n", COLOR_WHITE);
    bool disk_ok = fat_init();

    print(vga, cursor_x, cursor_y, "Boot: tasks...\n", COLOR_WHITE);
    init_tasks();

    print(vga, cursor_x, cursor_y, "\nKernel started successfully.\n", COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "IDT + IRQ0 + IRQ1 + IRQ12 enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "PIT timer: 100 Hz.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Physical memory manager enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Paging enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Kernel heap enabled.\n", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, "Preemptive scheduler + Ring 3 + mouse enabled.\n", COLOR_WHITE);
    if (initrd_ok)
    {
        const InitrdState* initrd = initrd_get_state();
        print(vga, cursor_x, cursor_y, "Initrd USTAR mounted at / (", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, initrd->boot_info.size, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, " bytes).\n", COLOR_WHITE);
    }
    else
    {
        const InitrdState* initrd = initrd_get_state();
        print(vga, cursor_x, cursor_y, "Initrd unavailable (", COLOR_RED);
        print(vga, cursor_x, cursor_y, initrd_status_string(initrd->status), COLOR_RED);
        print(vga, cursor_x, cursor_y, ").\n", COLOR_RED);
    }

    if (disk_ok)
    {
        FatDiskInfo disk;
        fat_get_disk_info(&disk);
        print(vga, cursor_x, cursor_y,
              disk.is_fat32 ? "Disk: FAT32 mounted at /disk ("
                            : "Disk: FAT16 mounted at /disk (",
              COLOR_WHITE);
        print(vga, cursor_x, cursor_y, disk.gpt ? "GPT, " : "MBR, ", COLOR_CYAN);
        print(vga, cursor_x, cursor_y, disk.device_name, COLOR_CYAN);
        print(vga, cursor_x, cursor_y, ", ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, disk.total_sectors / 2, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, " KiB, ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, disk.free_bytes, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, " bytes free).\n", COLOR_WHITE);
    }
    else
    {
        print(vga, cursor_x, cursor_y, "Disk: no FAT volume (", COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, fat_status_string(fat_get_status()), COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, ").\n", COLOR_YELLOW);
    }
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
            unsigned int flags = irq_save();
            int wheel = mouse_wheel_delta;
            mouse_wheel_delta = 0;
            irq_restore(flags);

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

        // The UART has no IRQ handler, so drain it from the idle loop.
        // This makes the shell usable from a headless COM1 session.
        while (serial_has_data())
        {
            int serial_key = serial_read_char();

            if (serial_key < 0)
            {
                break;
            }

            if (serial_key == '\r')
            {
                serial_key = '\n';
            }
            else if (serial_key == 0x7F)
            {
                serial_key = '\b';
            }

            if (serial_key == '\n' ||
                serial_key == '\b' ||
                (serial_key >= 32 && serial_key <= 126))
            {
                keyboard_push(serial_key);
            }
        }

        int key = KEY_NONE;
        if (!keyboard_try_get(key))
        {
            asm volatile("hlt");
            continue;
        }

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

