#pragma once

// Minimal freestanding userland library for MyOS Ring 3 ELF programs.

extern "C" int user_main(int argc, char** argv);

extern "C" void sys_exit(int code);
extern "C" unsigned int sys_write(int fd, const void* buffer, unsigned int size);
extern "C" int sys_read(int fd, void* buffer, unsigned int size);
extern "C" int sys_open(const char* path, int flags);
extern "C" int sys_close(int fd);
extern "C" int sys_lseek(int fd, unsigned int offset);
extern "C" int sys_thread_create(unsigned int entry, unsigned int stack);
extern "C" int sys_brk(unsigned int address);

unsigned int getpid();
unsigned int getppid();
unsigned int gettid();
unsigned int sys_ticks();
void sys_yield();
void sys_sleep(unsigned int milliseconds);

void putchar(char c);
void print(const char* text);
void print_num(unsigned int value);
void print_int(int value);
void print_hex(unsigned int value);
void write_buffer(const void* buffer, unsigned int size);
int open_file(const char* path);
int read_file(int fd, void* buffer, unsigned int size);
int close_file(int fd);

int thread_create(void (*entry)(void*), void* stack_top, void* argument);

static inline unsigned int user_syscall0(unsigned int number)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(number)
        : "memory", "cc"
    );
    return result;
}

static inline unsigned int user_syscall1(
    unsigned int number,
    unsigned int arg1
)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(number), "b"(arg1)
        : "memory", "cc"
    );
    return result;
}

static inline unsigned int user_syscall2(
    unsigned int number,
    unsigned int arg1,
    unsigned int arg2
)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(number), "b"(arg1), "c"(arg2)
        : "memory", "cc"
    );
    return result;
}

static inline unsigned int user_syscall3(
    unsigned int number,
    unsigned int arg1,
    unsigned int arg2,
    unsigned int arg3
)
{
    unsigned int result;
    asm volatile(
        "int $0x80"
        : "=a"(result)
        : "0"(number), "b"(arg1), "c"(arg2), "d"(arg3)
        : "memory", "cc"
    );
    return result;
}
