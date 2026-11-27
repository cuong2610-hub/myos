#include "drivers/keyboard.h"
#include "arch/cpu.h"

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


