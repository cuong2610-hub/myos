#include "kernel/syscall.h"
#include "kernel/config.h"
#include "kernel/console.h"
#include "sched/task.h"
#include "mm/paging.h"
#include "mm/user_space.h"
#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "fs/vfs.h"

// ============================================================
// INT 0x80 system calls
//
// ABI: EAX = number, EBX = arg1, ECX = arg2, EDX = arg3, EAX = result.
// ============================================================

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

static int allocate_user_fd(int vfs_handle)
{
    for (int fd = 3; fd < MAX_PROCESS_FDS; fd++)
    {
        if (tasks[current_task].fds[fd] < 0)
        {
            tasks[current_task].fds[fd] = vfs_handle;
            return fd;
        }
    }
    return -1;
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
        frame[11] = 0xFFFFFFFF;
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
                frame[11] = 0xFFFFFFFF;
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
                frame[11] = 0xFFFFFFFF;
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
            if (arg1 != 1 && arg1 != 2)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            if (!user_range_is_valid(arg2, arg3, false))
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            console_write_buffer((const char*)arg2, arg3, COLOR_CYAN);
            frame[11] = arg3;
            return saved_esp;

        case 10:  // read(fd, buffer, count)
        {
            if (!user_range_is_valid(arg2, arg3, true))
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }

            if (arg1 == 0)
            {
                unsigned char* dst = (unsigned char*)arg2;
                unsigned int read = 0;
                while (read < arg3)
                {
                    int key = KEY_NONE;
                    if (!keyboard_try_get(key))
                    {
                        break;
                    }
                    if (key == '\n' || (key >= 32 && key <= 126))
                    {
                        dst[read++] = (unsigned char)key;
                    }
                }
                frame[11] = read;
                return saved_esp;
            }

            if (arg1 < 3 || arg1 >= MAX_PROCESS_FDS ||
                task.fds[arg1] < 0)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }

            int result = vfs_read(task.fds[arg1], (void*)arg2, arg3);
            frame[11] = (unsigned int)result;
            return saved_esp;
        }

        case 11:  // brk(new_break)
        {
            AddressSpace* space = task.space;
            if (space == 0)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            if (arg1 == 0)
            {
                frame[11] = space->brk;
                return saved_esp;
            }
            if (!user_space_brk(space, arg1))
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            frame[11] = space->brk;
            return saved_esp;
        }

        case 12:  // open(path, flags)
        {
            if (!user_string_is_valid((const char*)arg1, VFS_MAX_PATH))
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            int handle = vfs_open((const char*)arg1);
            if (handle < 0)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            int fd = allocate_user_fd(handle);
            if (fd < 0)
            {
                vfs_close(handle);
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            frame[11] = (unsigned int)fd;
            return saved_esp;
        }

        case 13:  // close(fd)
            if (arg1 < 3 || arg1 >= MAX_PROCESS_FDS ||
                task.fds[arg1] < 0)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            frame[11] = (unsigned int)vfs_close(task.fds[arg1]);
            task.fds[arg1] = -1;
            return saved_esp;

        case 14:  // lseek(fd, offset)
            if (arg1 < 3 || arg1 >= MAX_PROCESS_FDS ||
                task.fds[arg1] < 0)
            {
                frame[11] = 0xFFFFFFFF;
                return saved_esp;
            }
            frame[11] = (unsigned int)vfs_seek(task.fds[arg1], arg2);
            return saved_esp;

        case 15:  // thread_create(entry, user_stack)
            frame[11] = task_create_thread(arg1, arg2, 0);
            return saved_esp;

        case 16:  // ticks
            frame[11] = timer_ticks;
            return saved_esp;

        default:
            frame[11] = 0xFFFFFFFF;
            return saved_esp;
    }
}
