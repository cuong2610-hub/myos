#include "kernel/shell.h"
#include "kernel/selftest.h"
#include "kernel/syscall.h"
#include "arch/cpu.h"
#include "kernel/config.h"
#include "drivers/vga.h"
#include "drivers/pit.h"
#include "drivers/keyboard.h"
#include "drivers/mouse.h"
#include "drivers/serial.h"
#include "mm/pmm.h"
#include "mm/paging.h"
#include "mm/heap.h"
#include "sched/task.h"
#include "lib/string.h"
#include "user/demo.h"
const char* task_state_name(TaskState state)
{
    if (state == TASK_READY) return "READY";
    if (state == TASK_RUNNING) return "RUNNING";
    if (state == TASK_SLEEPING) return "SLEEPING";
    if (state == TASK_DEAD) return "DEAD";
    return "UNUSED";
}

const char* task_mode_name(TaskMode mode)
{
    return mode == TASK_MODE_USER ? "USER" : "KERNEL";
}


// ============================================================
// Commands
// ============================================================

void run_command(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    if (string_equal(command, ""))
    {
        return;
    }

    if (string_equal(command, "help"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nAvailable commands:\n",
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  help   Show commands\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  clear  Clear screen\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  cls    Alias of clear\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  about  OS information\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ver    Kernel version\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ticks  Timer ticks\n",
            COLOR_WHITE
        );

        print(vga, cursor_x, cursor_y,
              "  uptime Time since boot\n", COLOR_WHITE);

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mem    Memory information\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  alloc  Allocate one page\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  heap   Test kmalloc/kfree\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  paging Show paging state\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  map    Test page mapping\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  unmap  Unmap test page\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  ps     Show tasks\n",
            COLOR_WHITE
        );

        print(vga, cursor_x, cursor_y,
              "  run    Create a kernel worker\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  kill N Stop a task by PID\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  sleep N Sleep this shell task in milliseconds\n", COLOR_WHITE);
        print(vga, cursor_x, cursor_y,
              "  yield  Voluntarily yield the CPU\n", COLOR_WHITE);

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mouse  Mouse position/buttons/wheel\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  usertest Run Ring 3 syscall demo\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  selftest Run kernel self-tests\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  echo   Print text\n",
            COLOR_WHITE
        );

        return;
    }

    if (
        string_equal(command, "clear") ||
        string_equal(command, "cls")
    )
    {
        clear_screen(
            vga,
            cursor_x,
            cursor_y
        );

        return;
    }

    if (string_equal(command, "about"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMyOS v2.8\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "C++ kernel in 32-bit Protected Mode.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "IDT + IRQ0 + IRQ1 + IRQ12 enabled.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "E820 + physical memory manager.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Paging + kernel heap enabled.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Preemptive scheduler + Ring 3 + PS/2 mouse ready.\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "ver"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMyOS kernel v2.8\n",
            COLOR_CYAN
        );

        return;
    }

    if (string_equal(command, "ticks"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nTimer ticks: ",
            COLOR_CYAN
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            timer_ticks,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "uptime"))
    {
        unsigned int ticks = timer_ticks;
        print(vga, cursor_x, cursor_y, "\nUptime: ", COLOR_CYAN);
        print_number(vga, cursor_x, cursor_y, ticks / 100, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, ".", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, (ticks / 10) % 10, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, " seconds\n", COLOR_WHITE);
        return;
    }

    if (string_equal(command, "mem"))
    {
        unsigned int total_mb =
            (total_memory_pages * 4)
            / 1024;

        unsigned int used_pages =
            total_memory_pages -
            free_memory_pages;

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMemory information\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Managed RAM : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            total_mb,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            " MB\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Used pages  : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            used_pages,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Free pages  : ",
            COLOR_WHITE
        );

        print_number(
            vga,
            cursor_x,
            cursor_y,
            free_memory_pages,
            COLOR_GREEN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "alloc"))
    {
        unsigned int address =
            alloc_page();

        if (address == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "\nOut of memory.\n",
                COLOR_RED
            );

            return;
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nAllocated page at ",
            COLOR_GREEN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            address,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "heap"))
    {
        unsigned int before =
            free_memory_pages;

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nTesting kmalloc(100)...\n",
            COLOR_CYAN
        );

        void* block =
            kmalloc(100);

        if (block == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kmalloc failed.\n",
                COLOR_RED
            );

            return;
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "Address: ",
            COLOR_GREEN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            (unsigned int)block,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        if (free_memory_pages + 1 ==
            before)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "Allocation: OK\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "Allocation: ERROR\n",
                COLOR_RED
            );
        }

        kfree(block);

        if (free_memory_pages ==
            before)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kfree: OK\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "kfree: ERROR\n",
                COLOR_RED
            );
        }

        return;
    }

    if (string_equal(command, "paging"))
    {
        unsigned int cr0 =
            read_cr0();

        unsigned int cr3 =
            read_cr3();

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nPaging state\n",
            COLOR_CYAN
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "Enabled : ",
            COLOR_WHITE
        );

        if (cr0 & 0x80000000)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "YES\n",
                COLOR_GREEN
            );
        }
        else
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "NO\n",
                COLOR_RED
            );
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "CR3     : ",
            COLOR_WHITE
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            cr3,
            COLOR_YELLOW
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "map"))
    {
        unsigned int virtual_address =
            0x40000000;

        unsigned int physical =
            alloc_page();

        if (physical == 0)
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "\nNo free physical page.\n",
                COLOR_RED
            );

            return;
        }

        unsigned int old_physical = 0;
        if (!page_map_replace(
                virtual_address,
                physical,
                PAGE_FLAGS_KERNEL,
                &old_physical
            ) ||
            !page_is_present(virtual_address))
        {
            free_page(physical);

            print(
                vga,
                cursor_x,
                cursor_y,
                "\nMapping failed.\n",
                COLOR_RED
            );

            return;
        }

        if (old_physical != 0)
        {
            free_page(old_physical);
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMapped virtual ",
            COLOR_CYAN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            virtual_address,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            " -> physical ",
            COLOR_CYAN
        );

        print_hex(
            vga,
            cursor_x,
            cursor_y,
            physical,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    if (string_equal(command, "unmap"))
    {
        unsigned int virtual_address = 0x40000000;
        if (!page_is_present(virtual_address))
        {
            print(
                vga,
                cursor_x,
                cursor_y,
                "\nTest address is not mapped.\n",
                COLOR_YELLOW
            );
            return;
        }

        unsigned int physical = page_get_physical(virtual_address);
        page_unmap(virtual_address);
        if (physical != 0)
        {
            free_page(physical);
        }

        print(
            vga,
            cursor_x,
            cursor_y,
            "\nUnmapped ",
            COLOR_GREEN
        );
        print_hex(vga, cursor_x, cursor_y, virtual_address, COLOR_WHITE);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        return;
    }

    if (string_equal(command, "run"))
    {
        unsigned int pid = task_create_kernel("worker", task_worker_entry);
        if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nNo task slot or PID available.\n", COLOR_RED);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "\nStarted worker PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        return;
    }

    if (string_starts_with(command, "kill "))
    {
        unsigned int pid = 0;
        if (!parse_decimal_argument(command, "kill ", pid))
        {
            print(vga, cursor_x, cursor_y,
                  "\nUsage: kill <pid>\n", COLOR_RED);
        }
        else if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nPID 0 is the kernel shell and cannot be killed.\n", COLOR_RED);
        }
        else if (task_kill(pid))
        {
            print(vga, cursor_x, cursor_y, "\nKilled PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        else
        {
            print(vga, cursor_x, cursor_y,
                  "\nTask is missing, already dead, or currently running.\n",
                  COLOR_RED);
        }
        return;
    }

    if (string_equal(command, "yield"))
    {
        task_yield();
        print(vga, cursor_x, cursor_y, "\nYielded.\n", COLOR_GREEN);
        return;
    }

    if (string_starts_with(command, "sleep "))
    {
        unsigned int milliseconds = 0;
        if (!parse_decimal_argument(command, "sleep ", milliseconds) ||
            milliseconds > MAX_SLEEP_MS)
        {
            print(vga, cursor_x, cursor_y,
                  "\nUsage: sleep <milliseconds> (0..2147483640)\n", COLOR_RED);
            return;
        }

        task_sleep(milliseconds);
        print(vga, cursor_x, cursor_y, "\nSleep complete.\n", COLOR_GREEN);
        return;
    }

    if (string_equal(command, "ps"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nPID PPID STATE    PRI TICKS RUNS MODE   NAME\n",
            COLOR_CYAN
        );

        for (int i = 0; i < MAX_TASKS; i++)
        {
            if (tasks[i].state != TASK_UNUSED)
            {
                print_number(
                    vga,
                    cursor_x,
                    cursor_y,
                    tasks[i].pid,
                    COLOR_YELLOW
                );

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print_number(vga, cursor_x, cursor_y, tasks[i].ppid,
                             COLOR_YELLOW);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print(vga, cursor_x, cursor_y, task_state_name(tasks[i].state),
                      tasks[i].state == TASK_RUNNING ? COLOR_GREEN : COLOR_WHITE);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "   ",
                    COLOR_WHITE
                );

                print_number(vga, cursor_x, cursor_y, tasks[i].priority,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print_number(vga, cursor_x, cursor_y, tasks[i].cpu_ticks,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print_number(vga, cursor_x, cursor_y, tasks[i].runs,
                             COLOR_YELLOW);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);
                print(vga, cursor_x, cursor_y, task_mode_name(tasks[i].mode),
                      tasks[i].mode == TASK_MODE_USER ? COLOR_CYAN : COLOR_WHITE);
                print(vga, cursor_x, cursor_y, "   ", COLOR_WHITE);

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    tasks[i].name,
                    COLOR_WHITE
                );

                print(
                    vga,
                    cursor_x,
                    cursor_y,
                    "\n",
                    COLOR_WHITE
                );
            }
        }

        return;
    }

    if (string_equal(command, "mouse"))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\nMouse state\n",
            COLOR_CYAN
        );

        print(vga, cursor_x, cursor_y, "Present : ", COLOR_WHITE);
        if (mouse_present)
        {
            print(vga, cursor_x, cursor_y, "YES\n", COLOR_GREEN);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "NO\n", COLOR_RED);
        }

        print(vga, cursor_x, cursor_y, "X       : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_x, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Y       : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_y, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Wheel mode: ", COLOR_WHITE);
        if (mouse_wheel_supported)
        {
            print(vga, cursor_x, cursor_y, "YES\n", COLOR_GREEN);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "NO\n", COLOR_RED);
        }

        print(vga, cursor_x, cursor_y, "Wheel   : ", COLOR_WHITE);
        if (mouse_wheel < 0)
        {
            put_char(vga, cursor_x, cursor_y, '-', COLOR_YELLOW);
            print_number(vga, cursor_x, cursor_y, (unsigned int)(-mouse_wheel), COLOR_YELLOW);
        }
        else
        {
            print_number(vga, cursor_x, cursor_y, (unsigned int)mouse_wheel, COLOR_YELLOW);
        }
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

        print(vga, cursor_x, cursor_y, "Buttons : ", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, mouse_buttons, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        return;
    }

    if (string_equal(command, "usertest"))
    {
        unsigned int pid = task_create_user(
            "usertest",
            (unsigned int)user_program
        );

        if (pid == 0)
        {
            print(vga, cursor_x, cursor_y,
                  "\nUnable to create Ring 3 task.\n", COLOR_RED);
        }
        else
        {
            user_demo_x = 0;
            user_demo_y = 20;
            print(vga, cursor_x, cursor_y,
                  "\nRing 3 task scheduled, PID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        return;
    }

    if (string_equal(command, "selftest"))
    {
        run_selftest_suite(vga, cursor_x, cursor_y, "all");
        return;
    }

    if (string_starts_with(command, "selftest "))
    {
        run_selftest_suite(vga, cursor_x, cursor_y, command + 9);
        return;
    }

    if (string_starts_with(
        command,
        "echo "
    ))
    {
        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            command + 5,
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "\n",
            COLOR_WHITE
        );

        return;
    }

    print(
        vga,
        cursor_x,
        cursor_y,
        "\nUnknown command: ",
        COLOR_RED
    );

    print(
        vga,
        cursor_x,
        cursor_y,
        command,
        COLOR_RED
    );

    print(
        vga,
        cursor_x,
        cursor_y,
        "\nType 'help' for available commands.\n",
        COLOR_WHITE
    );
}


