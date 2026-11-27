#include "drivers/mouse.h"
#include "kernel/config.h"
#include "arch/cpu.h"
#include "drivers/pit.h"
#include "drivers/vga.h"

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

