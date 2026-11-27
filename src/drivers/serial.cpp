#include "drivers/serial.h"
#include "arch/cpu.h"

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

bool serial_has_data()
{
    if (!serial_ready)
    {
        return false;
    }

    return (inb(SERIAL_PORT + 5) & 0x01) != 0;
}

int serial_read_char()
{
    if (!serial_has_data())
    {
        return -1;
    }

    return (int)inb(SERIAL_PORT);
}


