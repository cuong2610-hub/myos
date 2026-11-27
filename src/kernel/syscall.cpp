#include "kernel/syscall.h"
#include "sched/task.h"
#include "mm/paging.h"
#include "drivers/pit.h"
#include "drivers/serial.h"
#include "kernel/config.h"

volatile int user_demo_x = 0;
volatile int user_demo_y = 20;

void user_demo_put_char(char c)
{
    volatile unsigned char* vga =
        (volatile unsigned char*)0xB8000;

    int x = user_demo_x;
    int y = user_demo_y;

    if (x < 0 || x >= VGA_WIDTH)
    {
        x = 0;
    }
    if (y < 0 || y >= VGA_HEIGHT)
    {
        y = VGA_HEIGHT - 1;
    }

    if (c == '\n')
    {
        serial_put_char('\r');
        serial_put_char('\n');
        x = 0;
        y++;
    }
    else if (c >= 0x20 && c <= 0x7E)
    {
        serial_put_char(c);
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
        if (tasks[current_task].pid <= 1)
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
        frame[11] = 0;
        return schedule_from_current(saved_esp, true);
    }

    if (syscall_number == 6)
    {
        unsigned int milliseconds = frame[8];
        if (tasks[current_task].pid == 1 || milliseconds > MAX_SLEEP_MS)
        {
            frame[11] = 0xFFFFFFFF;
            return saved_esp;
        }

        frame[11] = 0;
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

