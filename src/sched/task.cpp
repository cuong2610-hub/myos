#include "sched/task.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "arch/cpu.h"
#include "arch/gdt.h"
#include "drivers/pit.h"
#include "kernel/config.h"

// ============================================================
// Preemptive scheduler + context switching
// ============================================================


Task tasks[MAX_TASKS];

// Stacks are statically reserved in the shared, identity-mapped early kernel.
static unsigned int kernel_stacks[MAX_TASKS][TASK_STACK_WORDS]
    __attribute__((section(".bss")));
static unsigned int user_stacks[MAX_TASKS][TASK_STACK_WORDS]
    __attribute__((section(".bss"), aligned(4096)));

int current_task = 0;
unsigned int next_pid = 1;
volatile bool scheduler_enabled = false;
volatile unsigned int worker_counter = 0;

static inline unsigned int kernel_stack_top(int index)
{
    return (unsigned int)(kernel_stacks[index] + TASK_STACK_WORDS);
}

static inline unsigned int user_stack_top(int index)
{
    return (unsigned int)(user_stacks[index] + TASK_STACK_WORDS);
}


static void discard_unpublished_address_space(
    unsigned int cr3,
    unsigned int page_table,
    const unsigned int* stack_frames
)
{
    for (unsigned int i = 0; i < USER_STACK_PAGES; i++)
    {
        if (stack_frames[i] != 0)
        {
            free_page(stack_frames[i]);
        }
    }
    if (page_table != 0) free_page(page_table);
    if (cr3 != 0) free_page(cr3);
}

static bool create_user_address_space(int index)
{
    unsigned int flags = irq_save();
    if (index < 0 || index >= MAX_TASKS ||
        (read_cr3() & 0xFFFFF000) != PAGE_DIRECTORY)
    {
        irq_restore(flags);
        return false;
    }

    unsigned int cr3 = alloc_page();
    unsigned int user_table = alloc_page();
    unsigned int stack_frames[USER_STACK_PAGES] = {0};
    if (cr3 == 0 || user_table == 0)
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }

    for (unsigned int i = 0; i < USER_STACK_PAGES; i++)
    {
        stack_frames[i] = alloc_page();
        if (stack_frames[i] == 0)
        {
            discard_unpublished_address_space(cr3, user_table, stack_frames);
            irq_restore(flags);
            return false;
        }
        if (!map_page_scratch(stack_frames[i]))
        {
            discard_unpublished_address_space(cr3, user_table, stack_frames);
            irq_restore(flags);
            return false;
        }
        volatile unsigned int* contents =
            (volatile unsigned int*)PAGE_TABLE_SCRATCH;
        for (unsigned int word = 0; word < PAGE_SIZE / sizeof(unsigned int); word++)
        {
            contents[word] = 0;
        }
        unmap_page_scratch();
    }

    if (!map_page_scratch(cr3))
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }
    volatile unsigned int* new_directory =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    volatile unsigned int* kernel_directory = page_directory_entries();
    for (unsigned int i = 0; i < 1023; i++)
    {
        new_directory[i] = kernel_directory[i] & ~PAGE_FLAGS_USER;
    }
    new_directory[0] = user_table | PAGE_FLAGS_USER_RW;
    new_directory[1023] = cr3 | PAGE_FLAGS_KERNEL;
    unmap_page_scratch();

    if (!map_page_scratch(user_table))
    {
        discard_unpublished_address_space(cr3, user_table, stack_frames);
        irq_restore(flags);
        return false;
    }
    volatile unsigned int* new_table =
        (volatile unsigned int*)PAGE_TABLE_SCRATCH;
    volatile unsigned int* kernel_table = page_table_entries(0);
    for (unsigned int i = 0; i < 1024; i++)
    {
        new_table[i] = kernel_table[i];
    }

    for (int task = 0; task < MAX_TASKS; task++)
    {
        unsigned int stack_page =
            (user_stack_top(task) - TASK_STACK_SIZE) >> 12;
        for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
        {
            new_table[stack_page + page] &= ~PAGE_FLAGS_USER;
        }
    }

    // Grant Ring 3 read-only access to embedded user code and rodata only in
    // this process's private page table, keeping the kernel page directory
    // strictly supervisor-only.
    for (unsigned int address = (unsigned int)&__usertext_start;
         address < (unsigned int)&__usertext_end;
         address += PAGE_SIZE)
    {
        unsigned int page = address >> 12;
        if (page < 1024)
        {
            new_table[page] = (address & 0xFFFFF000) | PAGE_FLAGS_USER_RO;
        }
    }
    for (unsigned int address = (unsigned int)&__userrodata_start;
         address < (unsigned int)&__userrodata_end;
         address += PAGE_SIZE)
    {
        unsigned int page = address >> 12;
        if (page < 1024)
        {
            new_table[page] = (address & 0xFFFFF000) | PAGE_FLAGS_USER_RO;
        }
    }

    unsigned int stack_page =
        (user_stack_top(index) - TASK_STACK_SIZE) >> 12;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        new_table[stack_page + page] =
            stack_frames[page] | PAGE_FLAGS_USER_RW;
    }
    unmap_page_scratch();

    tasks[index].address_space_cr3 = cr3;
    tasks[index].user_page_table = user_table;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        tasks[index].user_stack_frames[page] = stack_frames[page];
    }
    irq_restore(flags);
    return true;
}

static void task_reset(int index)
{
    tasks[index].pid = 0;
    tasks[index].ppid = 0;
    tasks[index].name = 0;
    tasks[index].state = TASK_UNUSED;
    tasks[index].mode = TASK_MODE_KERNEL;
    tasks[index].priority = TASK_PRIORITY_NORMAL;
    tasks[index].cpu_ticks = 0;
    tasks[index].runtime_ms = 0;
    tasks[index].runs = 0;
    tasks[index].saved_esp = 0;
    tasks[index].kernel_stack_top = kernel_stack_top(index);
    tasks[index].user_stack_top = 0;
    tasks[index].address_space_cr3 = 0;
    tasks[index].user_page_table = 0;
    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        tasks[index].user_stack_frames[page] = 0;
    }
    tasks[index].sleep_until = 0;
    tasks[index].entry = 0;
}

bool task_is_valid(int index)
{
    return index >= 0 && index < MAX_TASKS;
}



static bool task_deadline_reached(unsigned int deadline)
{
    return (int)(timer_ticks - deadline) >= 0;
}

static void wake_sleeping_tasks()
{
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_SLEEPING &&
            task_deadline_reached(tasks[i].sleep_until))
        {
            tasks[i].state = TASK_READY;
            tasks[i].sleep_until = 0;
        }
    }
}

// Select the highest-priority READY task. Equal priorities are chosen in
// round-robin order starting after the interrupted task.
static int find_next_task()
{
    int best = -1;
    unsigned int best_priority = 0;

    for (int step = 1; step <= MAX_TASKS; step++)
    {
        int index = (current_task + step) % MAX_TASKS;
        if (tasks[index].state != TASK_READY)
        {
            continue;
        }

        if (best < 0 || tasks[index].priority > best_priority)
        {
            best = index;
            best_priority = tasks[index].priority;
        }
    }

    return best;
}

static bool create_user_address_space(int index);

static bool release_user_address_space(Task& task)
{
    unsigned int cr3 = task.address_space_cr3;
    if (cr3 == 0)
    {
        return true;
    }

    if ((read_cr3() & 0xFFFFF000) == cr3)
    {
        return false;
    }

    for (unsigned int page = 0; page < USER_STACK_PAGES; page++)
    {
        if (task.user_stack_frames[page] != 0)
        {
            free_page(task.user_stack_frames[page]);
            task.user_stack_frames[page] = 0;
        }
    }
    if (task.user_page_table != 0)
    {
        free_page(task.user_page_table);
        task.user_page_table = 0;
    }
    free_page(cr3);
    task.address_space_cr3 = 0;
    return true;
}

unsigned int activate_next_task()
{
    int previous = current_task;
    int next = find_next_task();
    if (next < 0)
    {
        // init_tasks always creates the idle task. This fallback protects the
        // interrupt return path if task state is corrupted.
        next = 1;
    }

    current_task = next;
    tasks[current_task].state = TASK_RUNNING;
    tasks[current_task].runs++;
    tss.esp0 = tasks[current_task].kernel_stack_top;
    unsigned int next_cr3 = tasks[current_task].mode == TASK_MODE_USER
        ? tasks[current_task].address_space_cr3
        : PAGE_DIRECTORY;
    if (next_cr3 == 0)
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }
    if ((read_cr3() & 0xFFFFF000) != next_cr3)
    {
        write_cr3(next_cr3);
    }

    if (previous != next && task_is_valid(previous) &&
        tasks[previous].state == TASK_DEAD &&
        tasks[previous].mode == TASK_MODE_USER)
    {
        release_user_address_space(tasks[previous]);
    }
    return tasks[current_task].saved_esp;
}

unsigned int terminate_current_user_task()
{
    if (!task_is_valid(current_task) ||
        tasks[current_task].mode != TASK_MODE_USER)
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }

    tasks[current_task].state = TASK_DEAD;
    tasks[current_task].entry = 0;
    tasks[current_task].saved_esp = 0;
    return activate_next_task();
}

// Save the complete ISR prefix supplied by assembly. The caller must already
// be in an interrupt gate, so IF is clear throughout state transitions.
unsigned int schedule_from_current(
    unsigned int saved_esp,
    bool make_current_ready
)
{
    if (!task_is_valid(current_task))
    {
        return saved_esp;
    }

    Task& current = tasks[current_task];
    current.saved_esp = saved_esp;

    if (make_current_ready && current.state == TASK_RUNNING)
    {
        current.state = TASK_READY;
    }

    return activate_next_task();
}

// ------------------------------------------------------------
// Kernel task entries
// ------------------------------------------------------------

extern "C" void task_idle_entry()
{
    while (1)
    {
        asm volatile("hlt");
    }
}

extern "C" void task_worker_entry()
{
    while (1)
    {
        worker_counter = worker_counter + 1;
    }
}

extern "C" void task_bootstrap()
{
    TaskFunction entry = tasks[current_task].entry;
    if (entry != 0)
    {
        entry();
    }

    // A kernel entry that returns becomes DEAD through the same lifecycle
    // path as a user exit. It cannot return into the synthetic frame.
    unsigned int syscall_result;
    asm volatile("int $0x80" : "=a"(syscall_result) : "0"(4) : "memory", "cc");
    while (1)
    {
        asm volatile("hlt");
    }
}

// ------------------------------------------------------------
// Build an artificial interrupt frame for a new task.
//
// isr_timer expects, from ESP upward:
// GS, FS, ES, DS,
// EDI, ESI, EBP, old ESP, EBX, EDX, ECX, EAX,
// EIP, CS, EFLAGS
// ------------------------------------------------------------

static unsigned int create_kernel_context(int index)
{
    // isr_timer/isr_syscall restore this exact 15-word prefix with POPs and
    // IRETD. New kernel tasks begin in task_bootstrap on their own stack.
    unsigned int* frame = kernel_stacks[index] + TASK_STACK_WORDS - 15;
    unsigned int* sp = frame;
    *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = (unsigned int)task_bootstrap;
    *sp++ = 0x08;
    *sp++ = 0x202;
    return (unsigned int)frame;
}

static unsigned int create_user_context(int index, unsigned int entry)
{
    // Ring 3 frames append user ESP and SS after EFLAGS. IRETD consumes all
    // 17 words and the TSS supplies this task's kernel_stack_top on entry.
    unsigned int* frame = kernel_stacks[index] + TASK_STACK_WORDS - 17;
    unsigned int* sp = frame;
    *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = entry;
    *sp++ = 0x1B;
    *sp++ = 0x202;
    *sp++ = user_stack_top(index);
    *sp++ = 0x23;
    return (unsigned int)frame;
}

static int find_task_slot()
{
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_UNUSED || tasks[i].state == TASK_DEAD)
        {
            return i;
        }
    }
    return -1;
}

static bool pid_in_use(unsigned int pid)
{
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (tasks[i].state != TASK_UNUSED &&
            tasks[i].state != TASK_DEAD &&
            tasks[i].pid == pid)
        {
            return true;
        }
    }
    return false;
}

static unsigned int allocate_pid()
{
    for (unsigned int attempts = 0; attempts < MAX_TASKS + 2; attempts++)
    {
        if (next_pid < 2)
        {
            next_pid = 2;
        }
        unsigned int pid = next_pid;
        next_pid++;
        if (next_pid < 2)
        {
            next_pid = 2;
        }
        if (!pid_in_use(pid))
        {
            return pid;
        }
    }
    return 0;
}

unsigned int task_create_kernel(const char* name, TaskFunction entry)
{
    if (entry == 0)
    {
        return 0;
    }

    unsigned int flags = irq_save();
    int slot = find_task_slot();
    if (slot < 0)
    {
        irq_restore(flags);
        return 0;
    }

    if (!release_user_address_space(tasks[slot]))
    {
        irq_restore(flags);
        return 0;
    }

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        irq_restore(flags);
        return 0;
    }

    task_reset(slot);
    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].name = name;
    tasks[slot].mode = TASK_MODE_KERNEL;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].entry = entry;
    tasks[slot].saved_esp = create_kernel_context(slot);
    tasks[slot].state = TASK_READY;
    irq_restore(flags);
    return pid;
}

unsigned int task_create_user(const char* name, unsigned int entry)
{
    if (entry == 0)
    {
        return 0;
    }

    unsigned int flags = irq_save();
    if ((read_cr3() & 0xFFFFF000) != PAGE_DIRECTORY)
    {
        irq_restore(flags);
        return 0;
    }

    int slot = find_task_slot();
    if (slot < 0)
    {
        irq_restore(flags);
        return 0;
    }

    if (!release_user_address_space(tasks[slot]))
    {
        irq_restore(flags);
        return 0;
    }

    task_reset(slot);
    if (!create_user_address_space(slot))
    {
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        release_user_address_space(tasks[slot]);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].name = name;
    tasks[slot].mode = TASK_MODE_USER;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].user_stack_top = user_stack_top(slot);
    tasks[slot].entry = (TaskFunction)entry;
    tasks[slot].saved_esp = create_user_context(slot, entry);
    tasks[slot].state = TASK_READY;
    irq_restore(flags);
    return pid;
}

void init_tasks()
{
    for (int i = 0; i < MAX_TASKS; i++)
    {
        task_reset(i);
    }

    current_task = 0;
    next_pid = 2;
    worker_counter = 0;

    tasks[0].pid = 0;
    tasks[0].ppid = 0;
    tasks[0].name = "kernel";
    tasks[0].state = TASK_RUNNING;
    tasks[0].mode = TASK_MODE_KERNEL;
    tasks[0].priority = TASK_PRIORITY_NORMAL;
    tasks[0].kernel_stack_top = 0x90000;
    tss.esp0 = tasks[0].kernel_stack_top;

    // PID 1 is a permanent low-priority idle task. It keeps a valid context
    // available when PID 0 sleeps and every ordinary task is blocked or dead.
    tasks[1].pid = 1;
    tasks[1].ppid = 0;
    tasks[1].name = "idle";
    tasks[1].state = TASK_READY;
    tasks[1].mode = TASK_MODE_KERNEL;
    tasks[1].priority = TASK_PRIORITY_IDLE;
    tasks[1].entry = task_idle_entry;
    tasks[1].saved_esp = create_kernel_context(1);

    task_create_kernel("task1", task_worker_entry);
    task_create_kernel("task2", task_worker_entry);
    task_create_kernel("task3", task_worker_entry);
}

// Called only from isr_timer. It saves the interrupted frame, performs tick
// accounting and wakeups, then returns the frame selected for normal IRETD.
extern "C" unsigned int timer_interrupt(unsigned int saved_esp)
{
    timer_ticks = timer_ticks + 1;

    if (!scheduler_enabled || !task_is_valid(current_task))
    {
        outb(0x20, 0x20);
        return saved_esp;
    }

    wake_sleeping_tasks();
    if (tasks[current_task].state == TASK_RUNNING)
    {
        tasks[current_task].cpu_ticks++;
        tasks[current_task].runtime_ms += 10;
    }

    unsigned int next_esp = schedule_from_current(saved_esp, true);
    outb(0x20, 0x20);
    return next_esp;
}

bool task_kill(unsigned int pid)
{
    unsigned int flags = irq_save();
    if (pid <= 1 || pid == tasks[current_task].pid)
    {
        irq_restore(flags);
        return false;
    }

    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].pid == pid && tasks[i].state != TASK_UNUSED &&
            tasks[i].state != TASK_DEAD)
        {
            if (tasks[i].mode == TASK_MODE_USER &&
                !release_user_address_space(tasks[i]))
            {
                irq_restore(flags);
                return false;
            }
            tasks[i].state = TASK_DEAD;
            tasks[i].sleep_until = 0;
            tasks[i].entry = 0;
            tasks[i].saved_esp = 0;
            irq_restore(flags);
            return true;
        }
    }
    irq_restore(flags);
    return false;
}


void task_yield()
{
    unsigned int syscall_result;
    asm volatile("int $0x80" : "=a"(syscall_result) : "0"(5) : "memory", "cc");
}

void task_sleep(unsigned int milliseconds)
{
    unsigned int syscall_result;
    asm volatile(
        "int $0x80"
        : "=a"(syscall_result)
        : "0"(6), "b"(milliseconds)
        : "memory", "cc"
    );
}


