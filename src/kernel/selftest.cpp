#include "kernel/selftest.h"
#include "arch/cpu.h"
#include "drivers/keyboard.h"
#include "drivers/pit.h"
#include "drivers/vga.h"
#include "kernel/config.h"
#include "kernel/syscall.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "sched/task.h"
#include "user/demo.h"

static volatile unsigned int st_worker_a_count = 0;
static volatile unsigned int st_worker_b_count = 0;
static volatile bool st_oneshot_ran = false;

static void st_worker_a()
{
    while (1)
    {
        st_worker_a_count = st_worker_a_count + 1;
        task_yield();
    }
}

static void st_worker_b()
{
    while (1)
    {
        st_worker_b_count = st_worker_b_count + 1;
        task_yield();
    }
}

static void st_oneshot()
{
    st_oneshot_ran = true;
}

static void st_report(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* name,
    bool passed
)
{
    print(vga, cursor_x, cursor_y, "[TEST] ", COLOR_CYAN);
    print(vga, cursor_x, cursor_y, name, COLOR_WHITE);
    print(vga, cursor_x, cursor_y, ": ", COLOR_WHITE);
    if (passed)
    {
        print(vga, cursor_x, cursor_y, "PASS\n", COLOR_GREEN);
    }
    else
    {
        print(vga, cursor_x, cursor_y, "FAIL\n", COLOR_RED);
    }
}

static bool wait_for_pid_dead(unsigned int pid, unsigned int timeout_ms)
{
    unsigned int elapsed = 0;
    while (elapsed < timeout_ms)
    {
        bool found_active = false;
        unsigned int flags = irq_save();
        for (int i = 2; i < MAX_TASKS; i++)
        {
            if (tasks[i].pid == pid &&
                tasks[i].state != TASK_UNUSED &&
                tasks[i].state != TASK_DEAD)
            {
                found_active = true;
                break;
            }
        }
        irq_restore(flags);

        if (!found_active)
        {
            return true;
        }
        task_sleep(10);
        elapsed += 10;
    }
    return false;
}

static bool test_pmm()
{
    unsigned int free_before = free_memory_pages;
    unsigned int p = alloc_page();
    if (p == 0 || (p & 0xFFF) != 0 || p < MEMORY_START)
    {
        return false;
    }
    if (free_memory_pages != free_before - 1)
    {
        free_page(p);
        return false;
    }

    // Invalid addresses must be ignored.
    free_page(0);
    free_page(0x1000);
    free_page(p + 1);
    if (free_memory_pages != free_before - 1)
    {
        free_page(p);
        return false;
    }

    free_page(p);
    if (free_memory_pages != free_before)
    {
        return false;
    }

    // Double free must not corrupt free page count.
    free_page(p);
    return free_memory_pages == free_before;
}

static bool test_heap()
{
    unsigned int free_before = free_memory_pages;
    unsigned int used_before = heap_used_pages();

    if (kmalloc(0) != 0) return false;
    if (kmalloc(0xFFFFFFFFU) != 0) return false;
    if (kmalloc(0xFFFFFFF0U) != 0) return false;
    if (kmalloc(0x80000000U) != 0) return false;
    if (kmalloc(1024U * PAGE_SIZE) != 0) return false;

    void* p1 = kmalloc(1);
    void* p2 = kmalloc(100);
    void* p3 = kmalloc(4096);
    void* p4 = kmalloc(8192);
    if (!p1 || !p2 || !p3 || !p4)
    {
        kfree(p1); kfree(p2); kfree(p3); kfree(p4);
        return false;
    }
    if (p1 == p2 || p2 == p3 || p3 == p4)
    {
        kfree(p1); kfree(p2); kfree(p3); kfree(p4);
        return false;
    }
    if (heap_used_pages() != used_before + 5 ||
        free_memory_pages != free_before - 5)
    {
        kfree(p1); kfree(p2); kfree(p3); kfree(p4);
        return false;
    }

    volatile unsigned char* b1 = (volatile unsigned char*)p1;
    volatile unsigned char* b2 = (volatile unsigned char*)p2;
    volatile unsigned char* b3 = (volatile unsigned char*)p3;
    volatile unsigned char* b4 = (volatile unsigned char*)p4;
    b1[0] = 0x11;
    b2[99] = 0x22;
    b3[4095] = 0x33;
    b4[0] = 0x44;
    b4[4096] = 0x55;
    b4[8191] = 0x66;
    if (b1[0] != 0x11 || b2[99] != 0x22 || b3[4095] != 0x33 ||
        b4[0] != 0x44 || b4[4096] != 0x55 || b4[8191] != 0x66)
    {
        kfree(p1); kfree(p2); kfree(p3); kfree(p4);
        return false;
    }

    // Free out of order and verify invalid / double frees are ignored.
    kfree(p2);
    kfree(p4);
    if (heap_used_pages() != used_before + 2 ||
        free_memory_pages != free_before - 2)
    {
        kfree(p1); kfree(p3);
        return false;
    }

    kfree(0);
    kfree((void*)0x1000);
    kfree((void*)((unsigned int)p1 + 4));
    kfree(p2);
    if (heap_used_pages() != used_before + 2 ||
        free_memory_pages != free_before - 2)
    {
        kfree(p1); kfree(p3);
        return false;
    }

    // First-fit reuse of freed slot p2.
    void* p5 = kmalloc(100);
    if (p5 != p2)
    {
        kfree(p1); kfree(p3); kfree(p5);
        return false;
    }
    kfree(p1);
    kfree(p3);
    kfree(p5);
    if (heap_used_pages() != used_before || free_memory_pages != free_before)
    {
        return false;
    }

    // Coalescing and interior-page free rejection.
    void* a = kmalloc(4096);
    void* b = kmalloc(4096);
    void* c = kmalloc(4096);
    if (!a || !b || !c)
    {
        kfree(a); kfree(b); kfree(c);
        return false;
    }
    kfree(a);
    kfree(b);
    void* d = kmalloc(8192);
    if (d != a)
    {
        kfree(c); kfree(d);
        return false;
    }
    kfree((void*)((unsigned int)d + PAGE_SIZE));
    if (heap_used_pages() != used_before + 3)
    {
        kfree(c); kfree(d);
        return false;
    }
    kfree(c);
    kfree(d);

    // Repeated allocate/free stress test (> old HEAP_MAX_BLOCKS=256).
    for (unsigned int iter = 0; iter < 500; iter++)
    {
        unsigned int sz = ((iter % 3) + 1) * PAGE_SIZE;
        void* blk = kmalloc(sz);
        if (!blk)
        {
            return false;
        }
        ((volatile unsigned int*)blk)[0] = iter;
        if (((volatile unsigned int*)blk)[0] != iter)
        {
            kfree(blk);
            return false;
        }
        kfree(blk);
    }

    return heap_used_pages() == used_before &&
           free_memory_pages == free_before;
}

static bool test_paging()
{
    unsigned int free_before = free_memory_pages;
    const unsigned int test_va = 0x40400000;

    if (page_is_present(test_va))
    {
        return false;
    }

    unsigned int pa1 = alloc_page();
    unsigned int pa2 = alloc_page();
    if (pa1 == 0 || pa2 == 0)
    {
        if (pa1) free_page(pa1);
        if (pa2) free_page(pa2);
        return false;
    }

    if (!page_map(test_va, pa1) ||
        !page_is_present(test_va) ||
        page_get_physical(test_va) != pa1)
    {
        page_unmap(test_va);
        free_page(pa1);
        free_page(pa2);
        return false;
    }

    volatile unsigned int* ptr = (volatile unsigned int*)test_va;
    *ptr = 0xCAFEBABE;
    if (*ptr != 0xCAFEBABE)
    {
        page_unmap(test_va);
        free_page(pa1);
        free_page(pa2);
        return false;
    }

    // Accidental overwrite with a different physical frame must be refused.
    if (page_map(test_va, pa2) || page_get_physical(test_va) != pa1)
    {
        page_unmap(test_va);
        free_page(pa1);
        free_page(pa2);
        return false;
    }

    // Explicit replacement returns the old physical frame for release.
    unsigned int old_pa = 0;
    if (!page_map_replace(test_va, pa2, PAGE_FLAGS_KERNEL, &old_pa) ||
        old_pa != pa1 ||
        page_get_physical(test_va) != pa2)
    {
        page_unmap(test_va);
        free_page(pa1);
        free_page(pa2);
        return false;
    }
    free_page(old_pa);

    *ptr = 0x12345678;
    if (*ptr != 0x12345678)
    {
        page_unmap(test_va);
        free_page(pa2);
        return false;
    }

    page_unmap(test_va);
    free_page(pa2);

    return !page_is_present(test_va) &&
           free_memory_pages == free_before;
}

static bool test_scheduler()
{
    unsigned int free_before = free_memory_pages;
    st_worker_a_count = 0;
    st_worker_b_count = 0;
    st_oneshot_ran = false;

    if (task_kill(0) || task_kill(1))
    {
        return false;
    }

    unsigned int pid_a = task_create_kernel("st_a", st_worker_a);
    unsigned int pid_b = task_create_kernel("st_b", st_worker_b);
    if (pid_a <= 1 || pid_b <= 1 || pid_a == pid_b)
    {
        if (pid_a > 1) task_kill(pid_a);
        if (pid_b > 1) task_kill(pid_b);
        return false;
    }

    unsigned int t0 = timer_ticks;
    task_sleep(50);
    unsigned int t1 = timer_ticks;
    if ((int)(t1 - t0) < 4)
    {
        task_kill(pid_a);
        task_kill(pid_b);
        return false;
    }

    if (st_worker_a_count == 0 || st_worker_b_count == 0)
    {
        task_kill(pid_a);
        task_kill(pid_b);
        return false;
    }

    if (!task_kill(pid_a) || task_kill(pid_a) || !task_kill(pid_b))
    {
        return false;
    }

    unsigned int pid_one = task_create_kernel("st_one", st_oneshot);
    if (pid_one <= 1 || !wait_for_pid_dead(pid_one, 500) || !st_oneshot_ran)
    {
        return false;
    }

    // Repeated task creation and destruction (> MAX_TASKS=16) for slot reuse.
    for (int i = 0; i < 32; i++)
    {
        st_oneshot_ran = false;
        unsigned int pid = task_create_kernel("st_rep", st_oneshot);
        if (pid <= 1 || !wait_for_pid_dead(pid, 500) || !st_oneshot_ran)
        {
            return false;
        }
    }

    return free_memory_pages == free_before;
}

static bool test_user_mode()
{
    unsigned int free_before = free_memory_pages;
    user_demo_x = 0;
    user_demo_y = 20;

    unsigned int pid_ok = task_create_user("r3test", (unsigned int)user_selftest_program);
    if (pid_ok <= 1 || !wait_for_pid_dead(pid_ok, 1000))
    {
        return false;
    }
    task_sleep(20);
    if (free_memory_pages != free_before)
    {
        return false;
    }

    unsigned int pid_fault = task_create_user("r3fault", (unsigned int)user_fault_program);
    if (pid_fault <= 1 || !wait_for_pid_dead(pid_fault, 1000))
    {
        return false;
    }
    task_sleep(20);
    if (free_memory_pages != free_before)
    {
        return false;
    }

    // Repeated Ring 3 create/exit cycles must leak zero frames.
    for (int i = 0; i < 8; i++)
    {
        unsigned int pid = task_create_user("r3loop", (unsigned int)user_selftest_program);
        if (pid <= 1 || !wait_for_pid_dead(pid, 1000))
        {
            return false;
        }
    }
    task_sleep(20);

    return free_memory_pages == free_before;
}

static bool test_input_and_irq()
{
    // Verify nested irq_save/irq_restore preserves interrupt state.
    unsigned int outer = irq_save();
    if (read_eflags() & 0x200)
    {
        irq_restore(outer);
        return false;
    }
    unsigned int inner = irq_save();
    if (read_eflags() & 0x200)
    {
        irq_restore(inner);
        irq_restore(outer);
        return false;
    }
    irq_restore(inner);
    if (read_eflags() & 0x200)
    {
        irq_restore(outer);
        return false;
    }

    // Drain any queued input, then test FIFO + overflow under disabled IF.
    int dummy = KEY_NONE;
    while (keyboard_try_get(dummy))
    {
    }
    if (keyboard_available() || keyboard_try_get(dummy))
    {
        irq_restore(outer);
        return false;
    }
    // Verify keyboard_try_get and keyboard_push did not re-enable IF.
    if (read_eflags() & 0x200)
    {
        irq_restore(outer);
        return false;
    }

    keyboard_push('A');
    keyboard_push('B');
    keyboard_push('C');
    if ((read_eflags() & 0x200) || !keyboard_available())
    {
        irq_restore(outer);
        return false;
    }

    int k1 = 0, k2 = 0, k3 = 0;
    if (!keyboard_try_get(k1) || !keyboard_try_get(k2) || !keyboard_try_get(k3) ||
        k1 != 'A' || k2 != 'B' || k3 != 'C' || keyboard_available())
    {
        irq_restore(outer);
        return false;
    }

    unsigned int dropped_before = keyboard_dropped;
    const unsigned int capacity = KEYBOARD_BUFFER_SIZE - 1;
    for (unsigned int i = 0; i < KEYBOARD_BUFFER_SIZE + 16; i++)
    {
        keyboard_push((int)(1000 + i));
    }

    unsigned int expected_drops = (KEYBOARD_BUFFER_SIZE + 16) - capacity;
    if (keyboard_dropped - dropped_before != expected_drops)
    {
        while (keyboard_try_get(dummy)) {}
        irq_restore(outer);
        return false;
    }

    for (unsigned int i = 0; i < capacity; i++)
    {
        int key = 0;
        if (!keyboard_try_get(key) || key != (int)(1000 + i))
        {
            while (keyboard_try_get(dummy)) {}
            irq_restore(outer);
            return false;
        }
    }

    bool empty_after = !keyboard_available();
    irq_restore(outer);
    return empty_after;
}

bool run_selftest_suite(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* target
)
{
    bool run_all = string_equal(target, "all") || string_equal(target, "");
    bool run_mem = run_all || string_equal(target, "mem");
    bool run_sched = run_all || string_equal(target, "sched");
    bool run_user = run_all || string_equal(target, "user");
    bool run_input = run_all || string_equal(target, "input");

    if (!run_mem && !run_sched && !run_user && !run_input)
    {
        print(vga, cursor_x, cursor_y,
              "\nUsage: selftest [all|mem|sched|user|input]\n", COLOR_RED);
        return false;
    }

    print(vga, cursor_x, cursor_y, "\nRunning MyOS v2.8 self-tests...\n", COLOR_CYAN);

    bool all_ok = true;

    if (run_mem)
    {
        bool pmm_ok = test_pmm();
        st_report(vga, cursor_x, cursor_y, "PMM", pmm_ok);
        bool heap_ok = test_heap();
        st_report(vga, cursor_x, cursor_y, "HEAP", heap_ok);
        bool paging_ok = test_paging();
        st_report(vga, cursor_x, cursor_y, "PAGING", paging_ok);
        all_ok = all_ok && pmm_ok && heap_ok && paging_ok;
    }

    if (run_sched)
    {
        bool sched_ok = test_scheduler();
        st_report(vga, cursor_x, cursor_y, "SCHEDULER", sched_ok);
        all_ok = all_ok && sched_ok;
    }

    if (run_user)
    {
        bool user_ok = test_user_mode();
        st_report(vga, cursor_x, cursor_y, "RING3", user_ok);
        all_ok = all_ok && user_ok;
    }

    if (run_input)
    {
        bool input_ok = test_input_and_irq();
        st_report(vga, cursor_x, cursor_y, "INPUT_IRQ", input_ok);
        all_ok = all_ok && input_ok;
    }

    if (all_ok)
    {
        print(vga, cursor_x, cursor_y, "SELFTEST_ALL_PASS\n", COLOR_GREEN);
    }
    else
    {
        print(vga, cursor_x, cursor_y, "SELFTEST_FAIL\n", COLOR_RED);
    }

    return all_ok;
}
