#include "kernel/syscall.h"
#include "kernel/config.h"
#include "kernel/console.h"
#include "kernel/service.h"
#include "kernel/signal.h"
#include "sched/task.h"
#include "mm/paging.h"
#include "mm/user_space.h"
#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "fs/fdtable.h"
#include "fs/vfs.h"
#include "ipc/futex.h"
#include "ipc/mqueue.h"
#include "ipc/pipe.h"

// ============================================================
// INT 0x80 system calls
//
// ABI: EAX = number, EBX = arg1, ECX = arg2, EDX = arg3, EAX = result.
// ============================================================

#define SYSCALL_ERROR 0xFFFFFFFFU
#define SYSCALL_RESTART 0xFFFFFFFEU
#define WAIT_INFINITE 0xFFFFFFFFU

extern "C" unsigned int dispatch_syscall(unsigned int saved_esp);

extern "C" unsigned int syscall_handler(unsigned int saved_esp)
{
    return dispatch_syscall(saved_esp);
}

static bool user_pointer_is_mapped(unsigned int address, bool writable)
{
    // Embedded Ring 3 programs live in the low kernel image pages; ELF
    // processes live in the private user window. Both are validated through
    // the current page tables rather than a fixed address range.
    if (address < 0x10000 || address >= USER_STACK_TOP)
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

    volatile unsigned int* page_table = page_table_entries(directory_index);
    unsigned int entry = page_table[(address >> 12) & 0x3FF];
    if (!(entry & 1) || !(entry & PAGE_FLAGS_USER))
    {
        return false;
    }
    if (writable && !(entry & 0x002))
    {
        return false;
    }
    return true;
}

static bool user_range_is_valid(
    unsigned int address,
    unsigned int size,
    bool writable
)
{
    if (size == 0)
    {
        return address >= 0x10000 && address < USER_STACK_TOP;
    }
    if (address < 0x10000 || address >= USER_STACK_TOP)
    {
        return false;
    }
    if (size > USER_STACK_TOP - address)
    {
        return false;
    }

    unsigned int first = address & 0xFFFFF000;
    unsigned int last = (address + size - 1) & 0xFFFFF000;
    for (unsigned int page = first; page <= last; page += PAGE_SIZE)
    {
        if (!user_pointer_is_mapped(page, writable))
        {
            return false;
        }
    }
    return true;
}

static bool user_string_is_valid(const char* str, unsigned int max_len)
{
    if (str == 0)
    {
        return false;
    }

    unsigned int address = (unsigned int)str;
    for (unsigned int i = 0; i < max_len; i++)
    {
        if (!user_pointer_is_mapped(address + i, false))
        {
            return false;
        }
        if (((const char*)(address + i))[0] == '\0')
        {
            return true;
        }
    }
    return false;
}

static FileTable* current_file_table(bool create)
{
    if (!task_is_valid(current_task))
    {
        return 0;
    }
    if (tasks[current_task].files == 0 && create)
    {
        tasks[current_task].files = file_table_create();
    }
    return tasks[current_task].files;
}

static SignalState* current_signal_state(bool create)
{
    if (!task_is_valid(current_task))
    {
        return 0;
    }
    if (tasks[current_task].signals == 0 && create)
    {
        tasks[current_task].signals = signal_state_create();
    }
    return tasks[current_task].signals;
}

static int allocate_user_fd(FileTable* table, FdType type, int handle)
{
    if (table == 0)
    {
        return -1;
    }
    // Keep 0/1/2 reserved for the shell's standard console descriptors.
    for (int fd = 3; fd < MAX_PROCESS_FDS; fd++)
    {
        if (table->entries[fd].type == FD_FREE)
        {
            table->entries[fd].type = type;
            table->entries[fd].handle = handle;
            return fd;
        }
    }
    return -1;
}

static FileDescriptor* current_fd(int fd)
{
    return file_table_get(current_file_table(false), fd);
}

// INT 0x80 is a trap gate, so IRQs stay enabled inside a syscall. Clearing IF
// around the state transition prevents a timer tick from waking the caller
// before it has actually left the CPU. The new task's IRETD restores its own
// EFLAGS, so no explicit restore is needed here.
static unsigned int block_restart(
    unsigned int saved_esp,
    WaitQueue* queue,
    unsigned int* frame
)
{
    frame[11] = SYSCALL_RESTART;
    asm volatile("cli");
    return task_block_prepared(saved_esp, queue);
}

static bool wait_add(WaitQueue* queue)
{
    return queue != 0 && wait_queue_add(queue, current_task);
}

static unsigned int sleep_restart(
    unsigned int saved_esp,
    WaitQueue* queue,
    unsigned int* frame
)
{
    frame[11] = SYSCALL_RESTART;
    asm volatile("cli");
    tasks[current_task].saved_esp = saved_esp;
    tasks[current_task].sleep_until = timer_ticks + 1;
    tasks[current_task].blocking_queue = queue;
    tasks[current_task].state = TASK_SLEEPING;
    return schedule_from_current(saved_esp, false);
}

static void copy_out_words(unsigned int address, const unsigned int* values, unsigned int count)
{
    unsigned int* destination = (unsigned int*)address;
    for (unsigned int i = 0; i < count; i++)
    {
        destination[i] = values[i];
    }
}

extern "C" unsigned int dispatch_syscall(unsigned int saved_esp)
{
    unsigned int* frame = (unsigned int*)saved_esp;
    unsigned int number = frame[11];
    unsigned int arg1 = frame[8];
    unsigned int arg2 = frame[10];
    unsigned int arg3 = frame[9];

    if (!task_is_valid(current_task))
    {
        frame[11] = SYSCALL_ERROR;
        return saved_esp;
    }

    Task& task = tasks[current_task];

    switch (number)
    {
        case 1:  // putchar
            console_put_char((char)(arg1 & 0xFF), COLOR_CYAN);
            frame[11] = 0;
            return saved_esp;

        case 2:  // print
            if (!user_string_is_valid((const char*)arg1, 256))
            {
                frame[11] = SYSCALL_ERROR;
            }
            else
            {
                console_write((const char*)arg1, COLOR_CYAN);
                frame[11] = 0;
            }
            return saved_esp;

        case 3:  // getpid
            frame[11] = task.pid;
            return saved_esp;

        case 4:  // exit(code)
            return task_exit_current((int)arg1);

        case 5:  // yield
            frame[11] = 0;
            return schedule_from_current(saved_esp, true);

        case 6:  // sleep(milliseconds)
        {
            // PID 1 is the permanent idle fallback and must never block. PID 0
            // is the boot/shell context; it may sleep like any other task now
            // that the idle task keeps the scheduler alive.
            if (task.pid == 1 || arg1 > MAX_SLEEP_MS)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = 0;
            unsigned int sleep_ticks = (arg1 + 9) / 10;
            if (sleep_ticks == 0)
            {
                return schedule_from_current(saved_esp, true);
            }
            task.sleep_until = timer_ticks + sleep_ticks;
            task.state = TASK_SLEEPING;
            return schedule_from_current(saved_esp, false);
        }

        case 7:  // getppid
            frame[11] = task.ppid;
            return saved_esp;

        case 8:  // gettid
            frame[11] = task.pid;
            return saved_esp;

        case 9:  // write(fd, buffer, count)
        {
            if (arg1 == 1 || arg1 == 2)
            {
                if (!user_range_is_valid(arg2, arg3, false))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                console_write_buffer((const char*)arg2, arg3, COLOR_CYAN);
                frame[11] = arg3;
                return saved_esp;
            }

            FileDescriptor* entry = current_fd((int)arg1);
            if (entry == 0 || !user_range_is_valid(arg2, arg3, false))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            if (entry->type != FD_PIPE_WRITE)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            const unsigned char* src = (const unsigned char*)arg2;
            unsigned int written = 0;
            while (written < arg3)
            {
                if (!pipe_has_readers(entry->handle))
                {
                    frame[11] = written > 0 ? (int)written : -1;
                    return saved_esp;
                }
                int count = pipe_write(
                    entry->handle,
                    src + written,
                    arg3 - written
                );
                if (count > 0)
                {
                    written += (unsigned int)count;
                    continue;
                }

                // A restart re-issues the entire write, so block only when no
                // bytes have been copied yet. Partial progress is returned.
                if (written > 0)
                {
                    frame[11] = (int)written;
                    return saved_esp;
                }

                WaitQueue* queue = pipe_write_queue(entry->handle);
                if (!wait_add(queue))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                // Recheck after enqueueing to avoid losing a wakeup.
                if (pipe_writable(entry->handle) == 0 &&
                    pipe_has_readers(entry->handle))
                {
                    return block_restart(saved_esp, queue, frame);
                }
                wait_queue_remove(queue, current_task);
                entry = current_fd((int)arg1);
                if (entry == 0 || entry->type != FD_PIPE_WRITE)
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
            }
            frame[11] = (int)written;
            return saved_esp;
        }

        case 10:  // read(fd, buffer, count)
        {
            if (!user_range_is_valid(arg2, arg3, true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            if (arg1 == 0)
            {
                unsigned char* dst = (unsigned char*)arg2;
                unsigned int read = 0;
                while (read < arg3)
                {
                    int key = KEY_NONE;
                    if (keyboard_try_get(key))
                    {
                        if (key == '\n' || (key >= 32 && key <= 126))
                        {
                            dst[read++] = (unsigned char)key;
                        }
                        continue;
                    }

                    // Return any characters already collected before blocking:
                    // a restarted syscall begins with an empty output buffer.
                    if (read > 0)
                    {
                        break;
                    }

                    // Blocking keyboard read: the IRQ handler wakes this queue
                    // as soon as a scancode arrives.
                    WaitQueue* queue = &keyboard_wait_queue;
                    if (!wait_add(queue))
                    {
                        break;
                    }
                    if (!keyboard_available())
                    {
                        return block_restart(saved_esp, queue, frame);
                    }
                    wait_queue_remove(queue, current_task);
                }
                frame[11] = (int)read;
                return saved_esp;
            }

            FileDescriptor* entry = current_fd((int)arg1);
            if (entry == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            if (entry->type == FD_VFS)
            {
                frame[11] = vfs_read(entry->handle, (void*)arg2, arg3);
                return saved_esp;
            }

            if (entry->type != FD_PIPE_READ)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            unsigned char* dst = (unsigned char*)arg2;
            unsigned int read = 0;
            while (read < arg3)
            {
                int count = pipe_read(entry->handle, dst + read, arg3 - read);
                if (count > 0)
                {
                    read += (unsigned int)count;
                    continue;
                }
                if (!pipe_has_writers(entry->handle))
                {
                    break;  // EOF
                }

                // A restart begins with an empty output buffer, so return
                // partial progress instead of blocking.
                if (read > 0)
                {
                    break;
                }

                WaitQueue* queue = pipe_read_queue(entry->handle);
                if (!wait_add(queue))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if (pipe_readable(entry->handle) == 0 &&
                    pipe_has_writers(entry->handle))
                {
                    return block_restart(saved_esp, queue, frame);
                }
                wait_queue_remove(queue, current_task);
                entry = current_fd((int)arg1);
                if (entry == 0 || entry->type != FD_PIPE_READ)
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
            }
            frame[11] = (int)read;
            return saved_esp;
        }

        case 11:  // brk(new_break)
        {
            AddressSpace* space = task.space;
            if (space == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            if (arg1 == 0)
            {
                frame[11] = space->brk;
                return saved_esp;
            }
            if (!user_space_brk(space, arg1))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = space->brk;
            return saved_esp;
        }

        case 12:  // open(path, flags)
        {
            if (!user_string_is_valid((const char*)arg1, VFS_MAX_PATH))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            FileTable* table = current_file_table(true);
            int handle = vfs_open((const char*)arg1);
            if (handle < 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            int fd = allocate_user_fd(table, FD_VFS, handle);
            if (fd < 0)
            {
                vfs_close(handle);
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = fd;
            return saved_esp;
        }

        case 13:  // close(fd)
        {
            if (arg1 < 3)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = file_table_close(current_file_table(false), (int)arg1);
            return saved_esp;
        }

        case 14:  // lseek(fd, offset)
        {
            FileDescriptor* entry = current_fd((int)arg1);
            if (entry == 0 || entry->type != FD_VFS)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = vfs_seek(entry->handle, arg2);
            return saved_esp;
        }

        case 15:  // thread_create(entry, user_stack)
            frame[11] = task_create_thread(arg1, arg2, 0);
            return saved_esp;

        case 16:  // ticks
            frame[11] = timer_ticks;
            return saved_esp;

        case 17:  // pipe(int fds[2])
        {
            if (!user_range_is_valid(arg1, 2 * sizeof(unsigned int), true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            FileTable* table = current_file_table(true);
            int id = pipe_create();
            if (id < 0 || table == 0)
            {
                if (id >= 0)
                {
                    pipe_close_read(id);
                    pipe_close_write(id);
                }
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            int read_fd = allocate_user_fd(table, FD_PIPE_READ, id);
            int write_fd = allocate_user_fd(table, FD_PIPE_WRITE, id);
            if (read_fd < 0 || write_fd < 0)
            {
                if (read_fd >= 0) file_table_close(table, read_fd);
                if (write_fd >= 0) file_table_close(table, write_fd);
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            unsigned int fds[2];
            fds[0] = (unsigned int)read_fd;
            fds[1] = (unsigned int)write_fd;
            copy_out_words(arg1, fds, 2);
            frame[11] = 0;
            return saved_esp;
        }

        case 18:  // mq_open(name)
        {
            if (!user_string_is_valid((const char*)arg1, MQ_NAME_MAX))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            FileTable* table = current_file_table(true);
            int id = mq_open((const char*)arg1);
            if (id < 0 || table == 0)
            {
                if (id >= 0) mq_close(id);
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            int fd = allocate_user_fd(table, FD_MQUEUE, id);
            if (fd < 0)
            {
                mq_close(id);
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = fd;
            return saved_esp;
        }

        case 19:  // mq_close(fd)
            if (arg1 < 3)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = file_table_close(current_file_table(false), (int)arg1);
            return saved_esp;

        case 20:  // mq_send(fd, data, size)
        {
            FileDescriptor* entry = current_fd((int)arg1);
            if (entry == 0 || entry->type != FD_MQUEUE ||
                arg3 > MQ_MESSAGE_SIZE ||
                !user_range_is_valid(arg2, arg3, false))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            while (1)
            {
                entry = current_fd((int)arg1);
                if (entry == 0 || entry->type != FD_MQUEUE)
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if (!mq_valid(entry->handle))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                int result = mq_send(entry->handle, (const void*)arg2, arg3);
                if (result >= 0)
                {
                    frame[11] = result;
                    return saved_esp;
                }

                WaitQueue* queue = mq_send_queue(entry->handle);
                if (!wait_add(queue))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if (mq_full(entry->handle))
                {
                    return block_restart(saved_esp, queue, frame);
                }
                wait_queue_remove(queue, current_task);
            }
        }

        case 21:  // mq_recv(fd, data, size)
        {
            if (!user_range_is_valid(arg2, arg3, true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            while (1)
            {
                FileDescriptor* entry = current_fd((int)arg1);
                if (entry == 0 || entry->type != FD_MQUEUE)
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if (!mq_valid(entry->handle))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                int result = mq_recv(entry->handle, (void*)arg2, arg3);
                if (result >= 0)
                {
                    frame[11] = result;
                    return saved_esp;
                }

                WaitQueue* queue = mq_recv_queue(entry->handle);
                if (!wait_add(queue))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if (mq_empty(entry->handle))
                {
                    return block_restart(saved_esp, queue, frame);
                }
                wait_queue_remove(queue, current_task);
            }
        }

        case 22:  // futex_wait(address, expected, timeout_ms)
        {
            if (!user_range_is_valid(arg1, sizeof(unsigned int), true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            volatile unsigned int* value = (volatile unsigned int*)arg1;
            SignalState* process = current_signal_state(true);
            WaitQueue* queue = futex_lookup(process, arg1, true);
            if (process == 0 || queue == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }

            if (arg3 == 0 || *value != arg2)
            {
                frame[11] = 0;
                return saved_esp;
            }

            if (arg3 == WAIT_INFINITE)
            {
                while (*value == arg2)
                {
                    if (!wait_add(queue))
                    {
                        frame[11] = SYSCALL_ERROR;
                        return saved_esp;
                    }
                    if (*value != arg2)
                    {
                        wait_queue_remove(queue, current_task);
                        break;
                    }
                    return block_restart(saved_esp, queue, frame);
                }
            }
            else
            {
                if (arg3 > MAX_SLEEP_MS)
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                unsigned int deadline = timer_ticks + (arg3 + 9) / 10;
                while (*value == arg2 && timer_ticks < deadline)
                {
                    if (!wait_add(queue))
                    {
                        frame[11] = SYSCALL_ERROR;
                        return saved_esp;
                    }
                    if (*value != arg2)
                    {
                        wait_queue_remove(queue, current_task);
                        break;
                    }
                    return sleep_restart(saved_esp, queue, frame);
                }
            }

            futex_release_if_empty(process, arg1);
            frame[11] = 0;
            return saved_esp;
        }

        case 23:  // futex_wake(address, count)
        {
            SignalState* process = current_signal_state(false);
            WaitQueue* queue = futex_lookup(process, arg1, false);
            if (queue == 0)
            {
                frame[11] = 0;
                return saved_esp;
            }

            unsigned int remaining = arg2;
            unsigned int woken = 0;

            // Timed futex waiters sleep but record the queue they sleep on.
            for (int i = 0; i < MAX_TASKS && woken < remaining; i++)
            {
                if (tasks[i].state == TASK_SLEEPING &&
                    tasks[i].blocking_queue == queue)
                {
                    wait_queue_remove(queue, i);
                    task_mark_ready(i);
                    woken++;
                }
            }
            if (remaining > woken)
            {
                int ready = wait_queue_wake_n(queue, remaining - woken);
                if (ready > 0)
                {
                    woken += (unsigned int)ready;
                }
            }
            futex_release_if_empty(process, arg1);
            frame[11] = (int)woken;
            return saved_esp;
        }

        case 24:  // sigsend(pid, sig)
        {
            if (arg1 <= 1)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            SignalResult result = signal_send(arg1, arg2);
            if (result == SIGNAL_INVALID)
            {
                frame[11] = SYSCALL_ERROR;
            }
            else if (result == SIGNAL_TERMINATE_SELF)
            {
                return task_exit_current(-(int)arg2);
            }
            else
            {
                frame[11] = 0;
            }
            return saved_esp;
        }

        case 25:  // sigwait(set, timeout_ms, out_signal)
        {
            if (arg3 != 0 && !user_range_is_valid(arg3, sizeof(unsigned int), true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            unsigned int set = arg1 & 0x7FFFFFFF;
            if (set == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            SignalState* state = current_signal_state(true);
            if (state == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            state->wait_set |= set;

            unsigned int start = timer_ticks;
            while (1)
            {
                unsigned int signal = signal_take_pending(state, set);
                if (signal != 0)
                {
                    if (arg3 != 0)
                    {
                        *((unsigned int*)arg3) = signal;
                    }
                    frame[11] = signal;
                    return saved_esp;
                }
                if (arg2 != WAIT_INFINITE &&
                    ((timer_ticks - start) * 10) >= arg2)
                {
                    frame[11] = 0;
                    return saved_esp;
                }

                WaitQueue* queue = &state->wait;
                if (!wait_add(queue))
                {
                    frame[11] = SYSCALL_ERROR;
                    return saved_esp;
                }
                if ((signal_pending_mask(state) & set) != 0)
                {
                    wait_queue_remove(queue, current_task);
                    continue;
                }
                return sleep_restart(saved_esp, queue, frame);
            }
        }

        case 26:  // sigprocmask(mask)
        {
            SignalState* state = current_signal_state(true);
            if (state == 0)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = state->blocked;
            state->blocked = arg1 & 0x7FFFFFFF;
            return saved_esp;
        }

        case 27:  // sigpending()
        {
            SignalState* state = current_signal_state(false);
            frame[11] = signal_pending_mask(state);
            return saved_esp;
        }

        case 28:  // service_register(name, queue_fd)
        {
            FileDescriptor* entry = current_fd((int)arg2);
            if (!user_string_is_valid((const char*)arg1, SERVICE_NAME_MAX) ||
                entry == 0 || entry->type != FD_MQUEUE)
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = service_register((const char*)arg1, entry->handle) ? 0 : SYSCALL_ERROR;
            return saved_esp;
        }

        case 29:  // service_lookup(name, pid_out, queue_out)
        {
            if (!user_string_is_valid((const char*)arg1, SERVICE_NAME_MAX) ||
                !user_range_is_valid(arg2, sizeof(unsigned int), true) ||
                !user_range_is_valid(arg3, sizeof(unsigned int), true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            unsigned int pid = 0;
            int queue_id = -1;
            bool found = service_lookup((const char*)arg1, &pid, &queue_id);
            if (found)
            {
                unsigned int values[2];
                values[0] = pid;
                values[1] = (unsigned int)queue_id;
                copy_out_words(arg2, values, 1);
                copy_out_words(arg3, values + 1, 1);
                frame[11] = 1;
            }
            else
            {
                frame[11] = 0;
            }
            return saved_esp;
        }

        case 30:  // service_unregister(name)
        {
            if (!user_string_is_valid((const char*)arg1, SERVICE_NAME_MAX))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            frame[11] = service_unregister((const char*)arg1) ? 0 : SYSCALL_ERROR;
            return saved_esp;
        }

        case 31:  // process_info(pid, out)
        {
            if (!user_range_is_valid(arg2, sizeof(ProcessInfo), true))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            ProcessInfo info;
            if (!task_get_process_info(arg1, &info))
            {
                frame[11] = SYSCALL_ERROR;
                return saved_esp;
            }
            copy_out_words(arg2, (const unsigned int*)&info,
                           sizeof(ProcessInfo) / sizeof(unsigned int));
            frame[11] = 0;
            return saved_esp;
        }

        case 32:  // set_priority(pid, priority)
            frame[11] = task_set_priority(arg1, arg2) ? 0 : SYSCALL_ERROR;
            return saved_esp;

        default:
            frame[11] = SYSCALL_ERROR;
            return saved_esp;
    }
}
