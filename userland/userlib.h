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

// v2.9.3 process and system service calls.
#define USER_WAIT_INFINITE 0xFFFFFFFFU
#define USER_SYSCALL_RESTART 0xFFFFFFFEU

#define USER_SIGHUP  1
#define USER_SIGINT  2
#define USER_SIGQUIT 3
#define USER_SIGKILL 9
#define USER_SIGUSR1 10
#define USER_SIGSEGV 11
#define USER_SIGUSR2 12
#define USER_SIGPIPE 13
#define USER_SIGTERM 15
#define USER_SIGCHLD 17
#define USER_SIGCONT 18
#define USER_SIGSTOP 19
#define USER_SIGNAL_BIT(sig) (1U << ((sig) - 1))

#define USER_PRIORITY_IDLE     0
#define USER_PRIORITY_NORMAL   1
#define USER_PRIORITY_HIGH     2
#define USER_PRIORITY_REALTIME 3

struct UserProcessInfo
{
    unsigned int pid;
    unsigned int ppid;
    unsigned int tgid;
    unsigned int threads;
    unsigned int open_fds;
    unsigned int cpu_ticks;
    unsigned int state;
    int exit_code;
};

extern "C" int sys_pipe(int fds[2]);
extern "C" int sys_mq_open(const char* name);
extern "C" int sys_mq_close(int fd);
extern "C" int sys_mq_send(int fd, const void* data, unsigned int size);
extern "C" int sys_mq_recv(int fd, void* data, unsigned int size);
extern "C" int sys_futex_wait(
    unsigned int* address,
    unsigned int expected,
    unsigned int timeout_ms
);
extern "C" int sys_futex_wake(unsigned int* address, unsigned int count);
extern "C" int sys_sigsend(unsigned int pid, unsigned int signal_number);
extern "C" unsigned int sys_sigwait(
    unsigned int set,
    unsigned int timeout_ms,
    unsigned int* out_signal
);
extern "C" unsigned int sys_sigprocmask(unsigned int mask);
extern "C" unsigned int sys_sigpending();
extern "C" int sys_service_register(const char* name, int queue_fd);
extern "C" int sys_service_lookup(
    const char* name,
    unsigned int* pid,
    unsigned int* queue_id
);
extern "C" int sys_service_unregister(const char* name);
extern "C" int sys_process_info(unsigned int pid, UserProcessInfo* info);
extern "C" int sys_set_priority(unsigned int pid, unsigned int priority);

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
