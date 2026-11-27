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

static const char r3_ok_msg[] __attribute__((section(".userrodata"))) =
    "R3_SYSCALL_OK\n";
static const char r3_fail_msg[] __attribute__((section(".userrodata"))) =
    "R3_SYSCALL_FAIL\n";
static const char r3_fault_start_msg[] __attribute__((section(".userrodata"))) =
    "R3_FAULT_START\n";
static const char r3_fault_survived_msg[] __attribute__((section(".userrodata"))) =
    "R3_FAULT_SURVIVED\n";

static __attribute__((section(".usertext"), always_inline)) inline unsigned int r3_syscall1(
    unsigned int num,
    unsigned int arg
)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(num), "b"(arg)
        : "memory", "cc"
    );
    return result;
}

static __attribute__((section(".usertext"), always_inline)) inline unsigned int r3_syscall0(
    unsigned int num
)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(num)
        : "memory", "cc"
    );
    return result;
}

extern "C" void user_selftest_program() __attribute__((section(".usertext")));
extern "C" void user_selftest_program()
{
    bool ok = true;

    unsigned int pid = r3_syscall0(3);
    if (pid <= 1)
    {
        ok = false;
    }

    char stack_msg[8];
    stack_msg[0] = 'R';
    stack_msg[1] = '3';
    stack_msg[2] = '_';
    stack_msg[3] = 'O';
    stack_msg[4] = 'K';
    stack_msg[5] = '\n';
    stack_msg[6] = '\0';
    if (r3_syscall1(2, (unsigned int)stack_msg) != 0)
    {
        ok = false;
    }

    // Invalid / supervisor-only pointers must be rejected without crashing.
    if (r3_syscall1(2, 0x00000000) != 0xFFFFFFFF) ok = false;
    if (r3_syscall1(2, 0x00010000) != 0xFFFFFFFF) ok = false;
    if (r3_syscall1(2, 0x000B8000) != 0xFFFFFFFF) ok = false;
    if (r3_syscall1(2, 0x01000000) != 0xFFFFFFFF) ok = false;
    if (r3_syscall1(2, 0xFFC00000) != 0xFFFFFFFF) ok = false;

    if (r3_syscall0(5) != 0) ok = false;
    if (r3_syscall1(6, 30) != 0) ok = false;

    r3_syscall1(2, (unsigned int)(ok ? r3_ok_msg : r3_fail_msg));
    r3_syscall0(4);

    while (1)
    {
        asm volatile("hlt");
    }
}

extern "C" void user_fault_program() __attribute__((section(".usertext")));
extern "C" void user_fault_program()
{
    r3_syscall1(2, (unsigned int)r3_fault_start_msg);

    // Attempt to write to supervisor-only kernel code. Hardware #PF must
    // terminate only this Ring 3 task.
    volatile unsigned int* kernel_ptr = (volatile unsigned int*)0x00010000;
    *kernel_ptr = 0xDEADBEEF;

    r3_syscall1(2, (unsigned int)r3_fault_survived_msg);
    r3_syscall0(4);
    while (1)
    {
        asm volatile("hlt");
    }
}

