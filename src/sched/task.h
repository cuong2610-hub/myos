#pragma once

#include "kernel/config.h"
#include "kernel/signal.h"
#include "mm/user_space.h"

#define MAX_TASKS 16
#define TASK_STACK_SIZE 8192
#define TASK_STACK_WORDS (TASK_STACK_SIZE / sizeof(unsigned int))
#define TASK_PRIORITY_IDLE 0
#define TASK_PRIORITY_NORMAL 1
#define TASK_PRIORITY_HIGH 2
#define TASK_PRIORITY_REALTIME 3
#define TASK_PRIORITY_MAX TASK_PRIORITY_REALTIME
#define TASK_QUANTUM_TICKS 3
#define MAX_SLEEP_MS 2147483640U

enum TaskState
{
    TASK_UNUSED,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_BLOCKED,
    TASK_DEAD
};

enum TaskMode
{
    TASK_MODE_KERNEL,
    TASK_MODE_USER
};

typedef void (*TaskFunction)();

struct FileTable;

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
    unsigned int quantum;
    unsigned int ready_since;
    unsigned int cpu_ticks;
    unsigned int runtime_ms;
    unsigned int runs;
    unsigned int saved_esp;
    unsigned int kernel_stack_top;
    unsigned int user_stack_top;
    AddressSpace* space;
    bool space_ref_held;
    FileTable* files;
    SignalState* signals;
    int exit_code;
    unsigned int sleep_until;
    WaitQueue* blocking_queue;
    TaskFunction entry;
};

extern Task tasks[MAX_TASKS];
extern int current_task;
extern unsigned int next_pid;
extern volatile bool scheduler_enabled;
extern volatile unsigned int worker_counter;

struct ProcessInfo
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
bool task_kill_space(SignalState* state, int exit_code);
bool task_wait(unsigned int pid, int* exit_code, unsigned int timeout_ms);
bool task_get_process_info(unsigned int pid, ProcessInfo* info);
bool task_set_priority(unsigned int pid, unsigned int priority);
void task_yield();
void task_sleep(unsigned int milliseconds);
unsigned int task_block_current(unsigned int saved_esp, WaitQueue* queue);
unsigned int task_block_prepared(unsigned int saved_esp, WaitQueue* queue);
void task_mark_ready(int index);
void task_wake_index(int index);
int task_find_by_pid(unsigned int pid);
unsigned int task_current_tgid();
unsigned int activate_next_task();
unsigned int terminate_current_user_task();
unsigned int task_exit_current(int exit_code);
unsigned int schedule_from_current(unsigned int saved_esp, bool make_current_ready);

extern "C" unsigned int timer_interrupt(unsigned int saved_esp);
extern "C" void task_idle_entry();
extern "C" void task_worker_entry();
extern "C" void task_bootstrap();

bool task_is_valid(int index);
