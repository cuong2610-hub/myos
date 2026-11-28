#pragma once

#include "kernel/config.h"
#include "mm/user_space.h"

#define MAX_TASKS 16
#define TASK_STACK_SIZE 8192
#define TASK_STACK_WORDS (TASK_STACK_SIZE / sizeof(unsigned int))
#define TASK_PRIORITY_NORMAL 1
#define TASK_PRIORITY_IDLE 0
#define MAX_SLEEP_MS 2147483640U

enum TaskState
{
    TASK_UNUSED,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_DEAD
};

enum TaskMode
{
    TASK_MODE_KERNEL,
    TASK_MODE_USER
};

typedef void (*TaskFunction)();

struct Task
{
    unsigned int pid;
    unsigned int ppid;
    unsigned int tgid;
    char name[MAX_TASK_NAME];
    TaskState state;
    TaskMode mode;
    bool is_thread;
    unsigned int priority;
    unsigned int cpu_ticks;
    unsigned int runtime_ms;
    unsigned int runs;
    unsigned int saved_esp;
    unsigned int kernel_stack_top;
    unsigned int user_stack_top;
    AddressSpace* space;
    bool space_ref_held;
    int fds[MAX_PROCESS_FDS];
    int exit_code;
    unsigned int sleep_until;
    TaskFunction entry;
};

extern Task tasks[MAX_TASKS];
extern int current_task;
extern unsigned int next_pid;
extern volatile bool scheduler_enabled;
extern volatile unsigned int worker_counter;

void init_tasks();
unsigned int task_create_kernel(const char* name, TaskFunction entry);
unsigned int task_create_user(const char* name, unsigned int entry);
unsigned int task_create_elf(
    const char* name,
    const void* image,
    unsigned int size
);
unsigned int task_create_thread(
    unsigned int entry,
    unsigned int user_stack,
    unsigned int argument
);
bool task_kill(unsigned int pid);
bool task_wait(unsigned int pid, int* exit_code, unsigned int timeout_ms);
void task_yield();
void task_sleep(unsigned int milliseconds);
unsigned int activate_next_task();
unsigned int terminate_current_user_task();
unsigned int task_exit_current(int exit_code);
unsigned int schedule_from_current(unsigned int saved_esp, bool make_current_ready);

extern "C" unsigned int timer_interrupt(unsigned int saved_esp);
extern "C" void task_idle_entry();
extern "C" void task_worker_entry();
extern "C" void task_bootstrap();

bool task_is_valid(int index);
