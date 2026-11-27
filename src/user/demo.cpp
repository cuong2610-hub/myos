#include "user/demo.h"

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

