#include "userlib.h"

// ============================================================
// Freestanding userland helpers
// ============================================================

extern "C" void* memcpy(void* destination, const void* source, unsigned int size)
{
    unsigned char* dst = (unsigned char*)destination;
    const unsigned char* src = (const unsigned char*)source;
    for (unsigned int i = 0; i < size; i++)
    {
        dst[i] = src[i];
    }
    return destination;
}

extern "C" void* memset(void* destination, int value, unsigned int size)
{
    unsigned char* dst = (unsigned char*)destination;
    for (unsigned int i = 0; i < size; i++)
    {
        dst[i] = (unsigned char)value;
    }
    return destination;
}

extern "C" unsigned int strlen(const char* text)
{
    unsigned int length = 0;
    while (text[length] != '\0')
    {
        length++;
    }
    return length;
}

extern "C" void sys_exit(int code)
{
    user_syscall1(4, (unsigned int)code);
    while (1)
    {
        asm volatile("hlt");
    }
}

extern "C" unsigned int sys_write(
    int fd,
    const void* buffer,
    unsigned int size
)
{
    return user_syscall3(9, (unsigned int)fd, (unsigned int)buffer, size);
}

extern "C" int sys_read(int fd, void* buffer, unsigned int size)
{
    return (int)user_syscall3(10, (unsigned int)fd, (unsigned int)buffer, size);
}

extern "C" int sys_open(const char* path, int flags)
{
    return (int)user_syscall2(12, (unsigned int)path, (unsigned int)flags);
}

extern "C" int sys_close(int fd)
{
    return (int)user_syscall1(13, (unsigned int)fd);
}

extern "C" int sys_lseek(int fd, unsigned int offset)
{
    return (int)user_syscall2(14, (unsigned int)fd, offset);
}

extern "C" int sys_thread_create(unsigned int entry, unsigned int stack)
{
    return (int)user_syscall2(15, entry, stack);
}

extern "C" int sys_brk(unsigned int address)
{
    return (int)user_syscall1(11, address);
}

unsigned int getpid()
{
    return user_syscall0(3);
}

unsigned int getppid()
{
    return user_syscall0(7);
}

unsigned int gettid()
{
    return user_syscall0(8);
}

unsigned int sys_ticks()
{
    return user_syscall0(16);
}

void sys_yield()
{
    user_syscall0(5);
}

void sys_sleep(unsigned int milliseconds)
{
    user_syscall1(6, milliseconds);
}

void putchar(char c)
{
    user_syscall1(1, (unsigned int)(unsigned char)c);
}

void write_buffer(const void* buffer, unsigned int size)
{
    sys_write(1, buffer, size);
}

void print(const char* text)
{
    if (text != 0)
    {
        write_buffer(text, strlen(text));
    }
}

void print_num(unsigned int value)
{
    char buffer[12];
    int length = 0;

    if (value == 0)
    {
        putchar('0');
        return;
    }

    while (value > 0 && length < 11)
    {
        buffer[length++] = (char)('0' + (value % 10));
        value /= 10;
    }
    while (length > 0)
    {
        putchar(buffer[--length]);
    }
}

void print_int(int value)
{
    if (value < 0)
    {
        putchar('-');
        print_num((unsigned int)(-value));
    }
    else
    {
        print_num((unsigned int)value);
    }
}

void print_hex(unsigned int value)
{
    static const char digits[] = "0123456789ABCDEF";
    print("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
    {
        putchar(digits[(value >> shift) & 0xF]);
    }
}

int open_file(const char* path)
{
    return sys_open(path, 0);
}

int read_file(int fd, void* buffer, unsigned int size)
{
    return sys_read(fd, buffer, size);
}

int close_file(int fd)
{
    return sys_close(fd);
}

extern "C" void __thread_exit_trampoline()
{
    sys_exit(0);
}

int thread_create(void (*entry)(void*), void* stack_top, void* argument)
{
    unsigned int stack = (unsigned int)stack_top;
    stack &= ~0xFU;
    stack -= 8;

    unsigned int* frame = (unsigned int*)stack;
    frame[0] = (unsigned int)&__thread_exit_trampoline;
    frame[1] = (unsigned int)argument;

    return sys_thread_create((unsigned int)entry, stack);
}
