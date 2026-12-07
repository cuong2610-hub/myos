#include "sched/task.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "mm/user_space.h"
#include "arch/cpu.h"
#include "arch/gdt.h"
#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "fs/elf.h"
#include "fs/vfs.h"
#include "fs/fdtable.h"
#include "kernel/signal.h"
#include "kernel/service.h"
#include "ipc/pipe.h"
#include "ipc/mqueue.h"
#include "ipc/futex.h"
#include "kernel/config.h"

// ============================================================
// Preemptive scheduler, processes and threads
// ============================================================

Task tasks[MAX_TASKS];

// Kernel stacks are statically reserved in the shared, identity-mapped
// kernel image. User stacks live in each process's private address space.
static unsigned int kernel_stacks[MAX_TASKS - 1][TASK_STACK_WORDS]
    __attribute__((section(".bss")));

int current_task = 0;
unsigned int next_pid = 1;
volatile bool scheduler_enabled = false;
volatile unsigned int worker_counter = 0;

static inline unsigned int* kernel_stack(int index)
{
    return kernel_stacks[index - 1];
}

static inline unsigned int kernel_stack_top(int index)
{
    return index == 0
        ? 0x90000
        : (unsigned int)(kernel_stack(index) + TASK_STACK_WORDS);
}

static void copy_task_name(Task& task, const char* name)
{
    unsigned int i = 0;
    if (name != 0)
    {
        while (i < MAX_TASK_NAME - 1 && name[i] != '\0')
        {
            task.name[i] = name[i];
            i++;
        }
    }
    task.name[i] = '\0';
}

static void copy_basename(Task& task, const char* path)
{
    if (path == 0)
    {
        copy_task_name(task, "user");
        return;
    }

    unsigned int start = 0;
    for (unsigned int i = 0; path[i] != '\0'; i++)
    {
        if (path[i] == '/')
        {
            start = i + 1;
        }
    }
    copy_task_name(task, path + start);
}

static void task_reset(int index)
{
    Task& task = tasks[index];
    task.pid = 0;
    task.ppid = 0;
    task.tgid = 0;
    copy_task_name(task, "");
    task.state = TASK_UNUSED;
    task.mode = TASK_MODE_KERNEL;
    task.is_thread = false;
    task.priority = TASK_PRIORITY_NORMAL;
    task.quantum = 0;
    task.ready_since = timer_ticks;
    task.cpu_ticks = 0;
    task.runtime_ms = 0;
    task.runs = 0;
    task.saved_esp = 0;
    task.kernel_stack_top = kernel_stack_top(index);
    task.user_stack_top = 0;
    task.space = 0;
    task.space_ref_held = false;
    task.files = 0;
    task.signals = 0;
    task.exit_code = 0;
    task.sleep_until = 0;
    task.blocking_queue = 0;
    task.entry = 0;
}

bool task_is_valid(int index)
{
    return index >= 0 && index < MAX_TASKS;
}

// ------------------------------------------------------------
// Wait queues
// ------------------------------------------------------------

void wait_queue_init(WaitQueue* queue)
{
    if (queue == 0)
    {
        return;
    }
    queue->count = 0;
    for (unsigned int i = 0; i < WAIT_QUEUE_MAX; i++)
    {
        queue->tasks[i] = -1;
    }
}

bool wait_queue_contains(WaitQueue* queue, int task)
{
    if (queue == 0)
    {
        return false;
    }
    for (unsigned int i = 0; i < queue->count; i++)
    {
        if (queue->tasks[i] == task)
        {
            return true;
        }
    }
    return false;
}

bool wait_queue_add(WaitQueue* queue, int task)
{
    if (queue == 0 || queue->count >= WAIT_QUEUE_MAX)
    {
        return false;
    }
    if (wait_queue_contains(queue, task))
    {
        return true;
    }
    queue->tasks[queue->count++] = task;
    return true;
}

bool wait_queue_remove(WaitQueue* queue, int task)
{
    if (queue == 0)
    {
        return false;
    }
    for (unsigned int i = 0; i < queue->count; i++)
    {
        if (queue->tasks[i] == task)
        {
            queue->tasks[i] = queue->tasks[queue->count - 1];
            queue->count--;
            return true;
        }
    }
    return false;
}

void task_mark_ready(int index)
{
    if (!task_is_valid(index))
    {
        return;
    }
    if (tasks[index].blocking_queue != 0)
    {
        wait_queue_remove(tasks[index].blocking_queue, index);
    }
    tasks[index].state = TASK_READY;
    tasks[index].sleep_until = 0;
    tasks[index].blocking_queue = 0;
    tasks[index].ready_since = timer_ticks;
}

void task_wake_index(int index)
{
    if (!task_is_valid(index))
    {
        return;
    }
    if (tasks[index].state == TASK_BLOCKED)
    {
        task_mark_ready(index);
    }
}

int wait_queue_wake_one(WaitQueue* queue)
{
    if (queue == 0 || queue->count == 0)
    {
        return -1;
    }
    int index = queue->tasks[0];
    for (unsigned int i = 1; i < queue->count; i++)
    {
        queue->tasks[i - 1] = queue->tasks[i];
    }
    queue->count--;
    task_wake_index(index);
    return index;
}

int wait_queue_wake_n(WaitQueue* queue, unsigned int count)
{
    int woken = 0;
    while (count > 0 && queue != 0 && queue->count > 0)
    {
        if (wait_queue_wake_one(queue) < 0)
        {
            break;
        }
        woken++;
        count--;
    }
    return woken;
}

int wait_queue_wake_all(WaitQueue* queue)
{
    int woken = 0;
    while (queue != 0 && queue->count > 0)
    {
        if (wait_queue_wake_one(queue) < 0)
        {
            break;
        }
        woken++;
    }
    return woken;
}

unsigned int task_block_prepared(unsigned int saved_esp, WaitQueue* queue)
{
    if (!task_is_valid(current_task))
    {
        return saved_esp;
    }
    tasks[current_task].saved_esp = saved_esp;
    tasks[current_task].state = TASK_BLOCKED;
    tasks[current_task].blocking_queue = queue;
    return activate_next_task();
}

unsigned int task_block_current(unsigned int saved_esp, WaitQueue* queue)
{
    if (!task_is_valid(current_task))
    {
        return saved_esp;
    }
    if (queue != 0 && !wait_queue_add(queue, current_task))
    {
        // A full queue can only happen with more blocked tasks than slots;
        // fall back to a plain reschedule so the caller retries later.
        return schedule_from_current(saved_esp, true);
    }
    return task_block_prepared(saved_esp, queue);
}

int task_find_by_pid(unsigned int pid)
{
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].state != TASK_UNUSED && tasks[i].pid == pid)
        {
            return i;
        }
    }
    return -1;
}

unsigned int task_current_tgid()
{
    if (!task_is_valid(current_task))
    {
        return 0;
    }
    return tasks[current_task].tgid;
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
            task_mark_ready(i);
        }
    }
}

// Select the highest-priority READY task. Equal priorities are ordered by how
// long the task has been ready, so a short sleeper cannot repeatedly jump
// ahead of a task that has waited longer. The scan starts after the current
// slot to break exact ties round-robin.
static int find_next_task()
{
    int best = -1;
    unsigned int best_priority = 0;
    unsigned int best_age = 0;

    for (int step = 1; step <= MAX_TASKS; step++)
    {
        int index = (current_task + step) % MAX_TASKS;
        if (tasks[index].state != TASK_READY)
        {
            continue;
        }

        unsigned int age = timer_ticks - tasks[index].ready_since;
        if (best < 0 ||
            tasks[index].priority > best_priority ||
            (tasks[index].priority == best_priority && age > best_age))
        {
            best = index;
            best_priority = tasks[index].priority;
            best_age = age;
        }
    }

    return best;
}

// ------------------------------------------------------------
// Resource accounting
// ------------------------------------------------------------

static void finalize_task_locked(int index)
{
    Task& task = tasks[index];

    // Remove the slot from every wait queue before waking anybody else. A
    // stale entry could otherwise wake a completely unrelated task after the
    // slot has been reused for a new process.
    keyboard_wait_remove(index);
    pipe_remove_waiter(index);
    mqueue_remove_waiter(index);
    futex_remove_waiter(index);
    if (task.signals != 0)
    {
        wait_queue_remove(&task.signals->wait, index);
    }

    if (task.files != 0)
    {
        file_table_release(task.files);
        task.files = 0;
    }
    if (task.signals != 0)
    {
        bool process_gone = true;
        for (int j = 0; j < MAX_TASKS; j++)
        {
            if (j != index &&
                tasks[j].signals == task.signals &&
                tasks[j].state != TASK_UNUSED &&
                tasks[j].state != TASK_DEAD)
            {
                process_gone = false;
                break;
            }
        }
        if (process_gone)
        {
            service_remove_pid(task.tgid);
            futex_cleanup(task.signals);
        }
        signal_state_release(task.signals);
        task.signals = 0;
    }
    if (task.space != 0 && task.space_ref_held)
    {
        task.space_ref_held = false;
        if (task.space->refs > 0)
        {
            task.space->refs--;
        }
    }
    task.saved_esp = 0;
    task.entry = 0;
    task.user_stack_top = 0;
}

// Destroy address spaces whose last task has gone away. A space cannot be
// torn down while its CR3 is still loaded, so it waits for the next switch.
static void reap_spaces_locked()
{
    unsigned int active_cr3 = read_cr3() & 0xFFFFF000;

    for (int i = 0; i < MAX_TASKS; i++)
    {
        AddressSpace* space = tasks[i].space;
        if (space == 0 || space->destroyed ||
            space->refs != 0 || space->cr3 == active_cr3)
        {
            continue;
        }

        for (int j = 0; j < MAX_TASKS; j++)
        {
            if (tasks[j].space == space)
            {
                tasks[j].space = 0;
            }
        }
        user_space_destroy(space);
    }
}

static void prepare_slot_locked(int slot)
{
    if (tasks[slot].state == TASK_DEAD)
    {
        finalize_task_locked(slot);
    }
    reap_spaces_locked();
    task_reset(slot);
}

unsigned int activate_next_task()
{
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
    if (tasks[current_task].quantum == 0)
    {
        tasks[current_task].quantum =
            TASK_QUANTUM_TICKS + tasks[current_task].priority;
    }
    tss.esp0 = tasks[current_task].kernel_stack_top;

    AddressSpace* space = tasks[current_task].space;
    unsigned int next_cr3 = space != 0 ? space->cr3 : PAGE_DIRECTORY;
    if (next_cr3 == 0)
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }
    if ((read_cr3() & 0xFFFFF000) != next_cr3)
    {
        write_cr3(next_cr3);
    }

    // A task that has exited or faulted releases its resources once the CPU
    // no longer runs on its address space.
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (i != current_task && tasks[i].state == TASK_DEAD)
        {
            finalize_task_locked(i);
        }
    }
    reap_spaces_locked();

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

    AddressSpace* space = tasks[current_task].space;
    unsigned int parent = tasks[current_task].ppid;
    unsigned int tgid = tasks[current_task].tgid;
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (i != current_task && tasks[i].space == space &&
            tasks[i].state != TASK_UNUSED && tasks[i].state != TASK_DEAD)
        {
            tasks[i].state = TASK_DEAD;
            tasks[i].exit_code = -1;
            tasks[i].saved_esp = 0;
        }
    }

    service_remove_pid(tgid);
    futex_cleanup(tasks[current_task].signals);
    signal_notify_parent(parent, SIGCHLD);

    tasks[current_task].state = TASK_DEAD;
    tasks[current_task].exit_code = -1;
    tasks[current_task].entry = 0;
    tasks[current_task].saved_esp = 0;
    return activate_next_task();
}

unsigned int task_exit_current(int exit_code)
{
    // The shell (PID 0) and the idle fallback (PID 1) must never exit.
    // Kernel worker tasks (PID >= 2) and user processes may exit normally.
    if (!task_is_valid(current_task) ||
        (tasks[current_task].mode == TASK_MODE_KERNEL &&
         tasks[current_task].pid <= 1))
    {
        asm volatile("cli");
        while (1) { asm volatile("hlt"); }
    }

    Task& current = tasks[current_task];

    // A user process exit tears down every sibling thread in its address
    // space. Kernel tasks (including the shell and bootstrap tasks) simply
    // become DEAD so the scheduler can move on.
    if (current.mode == TASK_MODE_USER && !current.is_thread)
    {
        AddressSpace* space = current.space;
        for (int i = 0; i < MAX_TASKS; i++)
        {
            if (i != current_task && tasks[i].space == space &&
                tasks[i].state != TASK_UNUSED && tasks[i].state != TASK_DEAD)
            {
                tasks[i].state = TASK_DEAD;
                tasks[i].exit_code = exit_code;
                tasks[i].saved_esp = 0;
            }
        }
        service_remove_pid(current.tgid);
        futex_cleanup(current.signals);
    }

    signal_notify_parent(current.ppid, SIGCHLD);

    current.state = TASK_DEAD;
    current.exit_code = exit_code;
    current.entry = 0;
    current.saved_esp = 0;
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
        task_mark_ready(current_task);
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
// isr_timer/isr_syscall expect, from ESP upward:
// GS, FS, ES, DS,
// EDI, ESI, EBP, old ESP, EBX, EDX, ECX, EAX,
// EIP, CS, EFLAGS
// ------------------------------------------------------------

static unsigned int create_kernel_context(int index)
{
    unsigned int* frame = kernel_stack(index) + TASK_STACK_WORDS - 15;
    unsigned int* sp = frame;
    *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10; *sp++ = 0x10;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = (unsigned int)task_bootstrap;
    *sp++ = 0x08;
    *sp++ = 0x202;
    return (unsigned int)frame;
}

static unsigned int create_user_context(
    int index,
    unsigned int entry,
    unsigned int user_esp
)
{
    // Ring 3 frames append user ESP and SS after EFLAGS. IRETD consumes all
    // 17 words and the TSS supplies this task's kernel_stack_top on entry.
    unsigned int* frame = kernel_stack(index) + TASK_STACK_WORDS - 17;
    unsigned int* sp = frame;
    *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23; *sp++ = 0x23;
    for (int i = 0; i < 8; i++) *sp++ = 0;
    *sp++ = entry;
    *sp++ = 0x1B;
    *sp++ = 0x202;
    *sp++ = user_esp;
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

    prepare_slot_locked(slot);

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        irq_restore(flags);
        return 0;
    }

    SignalState* signals = signal_state_create();
    if (signals == 0)
    {
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].tgid = pid;
    tasks[slot].signals = signals;
    copy_task_name(tasks[slot], name);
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

    prepare_slot_locked(slot);

    AddressSpace* space = user_space_create(true);
    if (space == 0)
    {
        irq_restore(flags);
        return 0;
    }

    unsigned int user_esp = 0;
    if (!user_space_setup_stack(space, &user_esp, 0))
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    FileTable* files = file_table_create();
    if (files == 0)
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    SignalState* signals = signal_state_create();
    if (signals == 0)
    {
        file_table_release(files);
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].tgid = pid;
    copy_task_name(tasks[slot], name);
    tasks[slot].mode = TASK_MODE_USER;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].space = space;
    tasks[slot].space_ref_held = true;
    tasks[slot].files = files;
    tasks[slot].signals = signals;
    tasks[slot].user_stack_top = user_esp;
    tasks[slot].entry = (TaskFunction)entry;
    tasks[slot].saved_esp = create_user_context(slot, entry, user_esp);
    tasks[slot].state = TASK_READY;
    irq_restore(flags);
    return pid;
}

unsigned int task_create_elf(
    const char* name,
    const void* image,
    unsigned int size
)
{
    if (image == 0 || size == 0)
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

    prepare_slot_locked(slot);

    AddressSpace* space = user_space_create(false);
    if (space == 0)
    {
        irq_restore(flags);
        return 0;
    }

    unsigned int entry = 0;
    unsigned int image_end = 0;
    if (!elf_load(space, image, size, &entry, &image_end))
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    unsigned int user_esp = 0;
    if (!user_space_setup_stack(space, &user_esp, name))
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    unsigned int brk_start = user_align_up(image_end);
    if (brk_start >= space->brk_limit)
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }
    space->brk_start = brk_start;
    space->brk = brk_start;

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    FileTable* files = file_table_create();
    if (files == 0)
    {
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    SignalState* signals = signal_state_create();
    if (signals == 0)
    {
        file_table_release(files);
        user_space_release(space);
        task_reset(slot);
        irq_restore(flags);
        return 0;
    }

    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].tgid = pid;
    copy_basename(tasks[slot], name);
    tasks[slot].mode = TASK_MODE_USER;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].space = space;
    tasks[slot].space_ref_held = true;
    tasks[slot].files = files;
    tasks[slot].signals = signals;
    tasks[slot].user_stack_top = user_esp;
    tasks[slot].entry = (TaskFunction)entry;
    tasks[slot].saved_esp = create_user_context(slot, entry, user_esp);
    tasks[slot].state = TASK_READY;
    irq_restore(flags);
    return pid;
}

unsigned int task_create_thread(
    unsigned int entry,
    unsigned int user_stack,
    unsigned int argument
)
{
    (void)argument;

    unsigned int flags = irq_save();
    if (!task_is_valid(current_task) ||
        tasks[current_task].mode != TASK_MODE_USER ||
        tasks[current_task].space == 0)
    {
        irq_restore(flags);
        return 0;
    }

    AddressSpace* space = tasks[current_task].space;
    if (entry < USER_BASE || entry >= USER_STACK_BOTTOM ||
        user_stack <= USER_BASE || user_stack > USER_STACK_TOP ||
        !user_space_is_mapped(space, entry) ||
        !user_space_is_mapped(space, user_stack - 4))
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

    prepare_slot_locked(slot);

    unsigned int pid = allocate_pid();
    if (pid == 0)
    {
        irq_restore(flags);
        return 0;
    }

    tasks[slot].pid = pid;
    tasks[slot].ppid = tasks[current_task].pid;
    tasks[slot].tgid = tasks[current_task].tgid;
    copy_task_name(tasks[slot], tasks[current_task].name);
    tasks[slot].mode = TASK_MODE_USER;
    tasks[slot].is_thread = true;
    tasks[slot].priority = TASK_PRIORITY_NORMAL;
    tasks[slot].space = space;
    tasks[slot].space_ref_held = true;
    user_space_add_ref(space);
    tasks[slot].files = tasks[current_task].files;
    file_table_add_ref(tasks[slot].files);
    tasks[slot].signals = tasks[current_task].signals;
    signal_state_add_ref(tasks[slot].signals);
    tasks[slot].user_stack_top = user_stack;
    tasks[slot].entry = (TaskFunction)entry;
    tasks[slot].saved_esp = create_user_context(slot, entry, user_stack);
    tasks[slot].state = TASK_READY;
    irq_restore(flags);
    return pid;
}

void init_tasks()
{
    pipe_init();
    mqueue_init();
    futex_init();
    signal_init();
    service_init();
    wait_queue_init(&keyboard_wait_queue);

    for (int i = 0; i < MAX_TASKS; i++)
    {
        task_reset(i);
    }

    current_task = 0;
    next_pid = 2;
    worker_counter = 0;

    tasks[0].pid = 0;
    tasks[0].ppid = 0;
    tasks[0].tgid = 0;
    copy_task_name(tasks[0], "kernel");
    tasks[0].state = TASK_RUNNING;
    tasks[0].mode = TASK_MODE_KERNEL;
    tasks[0].priority = TASK_PRIORITY_NORMAL;
    tasks[0].kernel_stack_top = 0x90000;
    tss.esp0 = tasks[0].kernel_stack_top;

    // PID 1 is a permanent low-priority idle task. It keeps a valid context
    // available when PID 0 sleeps and every ordinary task is blocked or dead.
    tasks[1].pid = 1;
    tasks[1].ppid = 0;
    tasks[1].tgid = 1;
    copy_task_name(tasks[1], "idle");
    tasks[1].state = TASK_READY;
    tasks[1].mode = TASK_MODE_KERNEL;
    tasks[1].priority = TASK_PRIORITY_IDLE;
    tasks[1].entry = task_idle_entry;
    tasks[1].saved_esp = create_kernel_context(1);

    task_create_kernel("task1", task_worker_entry);
    task_create_kernel("task2", task_worker_entry);
    task_create_kernel("task3", task_worker_entry);
}

static bool higher_priority_task_ready()
{
    if (!task_is_valid(current_task))
    {
        return false;
    }
    unsigned int current_priority = tasks[current_task].priority;
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (i != current_task &&
            tasks[i].state == TASK_READY &&
            tasks[i].priority > current_priority)
        {
            return true;
        }
    }
    return false;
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
        if (tasks[current_task].quantum > 0)
        {
            tasks[current_task].quantum--;
        }
    }

    // A task keeps the CPU until its slice expires, unless a higher-priority
    // task becomes ready. This reduces needless context switches while keeping
    // priority preemption immediate.
    bool must_switch =
        tasks[current_task].state != TASK_RUNNING ||
        tasks[current_task].quantum == 0 ||
        higher_priority_task_ready();

    unsigned int next_esp = saved_esp;
    if (must_switch)
    {
        next_esp = schedule_from_current(saved_esp, true);
    }
    outb(0x20, 0x20);
    return next_esp;
}

bool task_kill(unsigned int pid)
{
    unsigned int flags = irq_save();
    if (pid <= 1)
    {
        irq_restore(flags);
        return false;
    }

    int target = -1;
    for (int i = 2; i < MAX_TASKS; i++)
    {
        if (tasks[i].pid == pid &&
            tasks[i].state != TASK_UNUSED &&
            tasks[i].state != TASK_DEAD)
        {
            target = i;
            break;
        }
    }
    if (target < 0 || target == current_task)
    {
        irq_restore(flags);
        return false;
    }

    AddressSpace* space = tasks[target].space;
    if (space != 0)
    {
        for (int i = 2; i < MAX_TASKS; i++)
        {
            if (tasks[i].space == space &&
                tasks[i].state != TASK_UNUSED &&
                tasks[i].state != TASK_DEAD)
            {
                tasks[i].state = TASK_DEAD;
                tasks[i].exit_code = -1;
                tasks[i].saved_esp = 0;
                finalize_task_locked(i);
            }
        }
    }
    else
    {
        tasks[target].state = TASK_DEAD;
        tasks[target].exit_code = -1;
        tasks[target].saved_esp = 0;
        finalize_task_locked(target);
    }

    signal_notify_parent(tasks[target].ppid, SIGCHLD);
    reap_spaces_locked();
    irq_restore(flags);
    return true;
}

bool task_kill_space(SignalState* state, int exit_code)
{
    unsigned int flags = irq_save();
    if (state == 0)
    {
        irq_restore(flags);
        return false;
    }

    bool killed = false;
    unsigned int parent = 0;
    unsigned int tgid = 0;
    for (int i = 2; i < MAX_TASKS; i++)
    {
        Task& task = tasks[i];
        if (task.signals != state ||
            task.state == TASK_UNUSED ||
            task.state == TASK_DEAD)
        {
            continue;
        }
        if (i == current_task)
        {
            // The running task must use task_exit_current(); freeing its
            // kernel stack here would corrupt the interrupt return path.
            continue;
        }
        if (!killed)
        {
            parent = task.ppid;
            tgid = task.tgid;
        }
        task.state = TASK_DEAD;
        task.exit_code = exit_code;
        task.saved_esp = 0;
        finalize_task_locked(i);
        killed = true;
    }

    if (killed)
    {
        service_remove_pid(tgid);
        futex_cleanup(state);
        signal_notify_parent(parent, SIGCHLD);
        reap_spaces_locked();
    }
    irq_restore(flags);
    return killed;
}

bool task_get_process_info(unsigned int pid, ProcessInfo* info)
{
    if (info == 0)
    {
        return false;
    }

    unsigned int flags = irq_save();
    int leader = -1;
    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_UNUSED)
        {
            continue;
        }
        if (tasks[i].tgid == pid && !tasks[i].is_thread)
        {
            leader = i;
            break;
        }
        if (leader < 0 && tasks[i].pid == pid)
        {
            leader = i;
        }
    }

    if (leader < 0)
    {
        irq_restore(flags);
        return false;
    }

    Task& task = tasks[leader];
    ProcessInfo result;
    result.pid = task.pid;
    result.ppid = task.ppid;
    result.tgid = task.tgid;
    result.threads = 0;
    result.open_fds = 0;
    result.cpu_ticks = 0;
    result.state = (unsigned int)task.state;
    result.exit_code = task.exit_code;

    for (int i = 0; i < MAX_TASKS; i++)
    {
        if (tasks[i].state == TASK_UNUSED || tasks[i].tgid != task.tgid)
        {
            continue;
        }
        result.threads++;
        result.cpu_ticks += tasks[i].cpu_ticks;
        if (result.open_fds == 0 && tasks[i].files != 0)
        {
            result.open_fds = file_table_open_count(tasks[i].files);
        }
    }

    *info = result;
    irq_restore(flags);
    return true;
}

bool task_set_priority(unsigned int pid, unsigned int priority)
{
    if (priority > TASK_PRIORITY_MAX)
    {
        return false;
    }

    unsigned int flags = irq_save();
    int target = task_find_by_pid(pid);
    if (target < 0)
    {
        irq_restore(flags);
        return false;
    }
    tasks[target].priority = priority;
    tasks[target].quantum = 0;
    irq_restore(flags);
    return true;
}

bool task_wait(unsigned int pid, int* exit_code, unsigned int timeout_ms)
{
    unsigned int elapsed = 0;

    while (1)
    {
        bool found = false;
        bool dead = false;
        int code = -1;

        unsigned int flags = irq_save();
        for (int i = 2; i < MAX_TASKS; i++)
        {
            if (tasks[i].pid == pid && tasks[i].state != TASK_UNUSED)
            {
                found = true;
                if (tasks[i].state == TASK_DEAD)
                {
                    dead = true;
                    code = tasks[i].exit_code;
                }
                break;
            }
        }
        irq_restore(flags);

        if (!found || dead)
        {
            if (exit_code != 0) *exit_code = code;
            return true;
        }

        if (elapsed >= timeout_ms)
        {
            return false;
        }

        task_sleep(10);
        elapsed += 10;
    }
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
