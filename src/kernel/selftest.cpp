#include "kernel/selftest.h"
#include "arch/cpu.h"
#include "drivers/ata.h"
#include "drivers/ahci.h"
#include "drivers/block.h"
#include "drivers/keyboard.h"
#include "drivers/pit.h"
#include "drivers/vga.h"
#include "kernel/config.h"
#include "kernel/service.h"
#include "kernel/signal.h"
#include "kernel/syscall.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/paging.h"
#include "mm/pmm.h"
#include "sched/task.h"
#include "user/demo.h"
#include "fs/ustar.h"
#include "fs/vfs.h"
#include "fs/initrd.h"
#include "fs/fat.h"
#include "fs/gpt.h"
#include "fs/elf.h"
#include "ipc/futex.h"
#include "ipc/mqueue.h"
#include "ipc/pipe.h"

static volatile unsigned int st_worker_a_count = 0;
static volatile unsigned int st_worker_b_count = 0;
static volatile bool st_oneshot_ran = false;

static volatile bool st_signal_ready = false;
static volatile bool st_signal_done = false;
static volatile unsigned int st_signal_result = 0;

static volatile bool st_service_ready = false;
static volatile bool st_service_done = false;

static volatile bool st_info_done = false;

static unsigned char st_gpt_image[3][512];

static unsigned int st_gpt_crc(const unsigned char* data, unsigned int size)
{
    unsigned int crc = 0xFFFFFFFFU;
    for (unsigned int i = 0; i < size; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

static void st_gpt_wr32(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static void st_gpt_wr64(unsigned char* p, unsigned long long value)
{
    st_gpt_wr32(p, (unsigned int)value);
    st_gpt_wr32(p + 4, (unsigned int)(value >> 32));
}

static bool st_gpt_read(
    void* ctx, unsigned long long lba, unsigned int count, void* buffer)
{
    (void)ctx;
    if (buffer == 0 || count == 0 || lba >= 3 || count > 3 - lba)
    {
        return false;
    }
    unsigned char* dst = (unsigned char*)buffer;
    for (unsigned int i = 0; i < count * 512; i++)
    {
        dst[i] = ((unsigned char*)st_gpt_image)[lba * 512 + i];
    }
    return true;
}

static bool st_gpt_write(
    void* ctx, unsigned long long lba, unsigned int count, const void* buffer)
{
    (void)ctx; (void)lba; (void)count; (void)buffer;
    return false;
}

static void st_gpt_seal(unsigned int entry_count)
{
    unsigned char* header = st_gpt_image[1];
    unsigned int entries_bytes = entry_count * 128;
    st_gpt_wr32(header + 88, st_gpt_crc(st_gpt_image[2], entries_bytes));
    st_gpt_wr32(header + 16, 0);
    st_gpt_wr32(header + 16, st_gpt_crc(header, 92));
}

static void st_gpt_fixture(unsigned int entry_count)
{
    for (unsigned int i = 0; i < sizeof(st_gpt_image); i++)
    {
        ((unsigned char*)st_gpt_image)[i] = 0;
    }
    unsigned char* header = st_gpt_image[1];
    const unsigned char signature[8] = {'E','F','I',' ','P','A','R','T'};
    for (int i = 0; i < 8; i++) header[i] = signature[i];
    st_gpt_wr32(header + 8, 0x00010000U);
    st_gpt_wr32(header + 12, 92);
    st_gpt_wr64(header + 24, 1);
    st_gpt_wr64(header + 32, 5);
    st_gpt_wr64(header + 40, 4);
    st_gpt_wr64(header + 48, 4);
    st_gpt_wr64(header + 72, 2);
    st_gpt_wr32(header + 80, entry_count);
    st_gpt_wr32(header + 84, 128);
    if (entry_count != 0)
    {
        unsigned char* entry = st_gpt_image[2];
        entry[0] = 1;
        st_gpt_wr64(entry + 32, 4);
        st_gpt_wr64(entry + 40, 4);
    }
    st_gpt_seal(entry_count);
}

static void st_gpt_protective_mbr(unsigned int start, unsigned int sectors)
{
    unsigned char* mbr = st_gpt_image[0];
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    unsigned char* entry = mbr + 446;
    entry[4] = 0xEE;
    st_gpt_wr32(entry + 8, start);
    st_gpt_wr32(entry + 12, sectors);
}

static bool test_gpt_validation()
{
    BlockDevice device = {};
    device.sectors = 6;
    device.max_request = 1;
    device.read = st_gpt_read;
    device.write = st_gpt_write;
    Partition output[4] = {};

    st_gpt_fixture(1);
    st_gpt_protective_mbr(1, 5);
    bool is_gpt = false;
    if (partition_scan(&device, output, 4, &is_gpt) != 1 || !is_gpt ||
        output[0].lba_start != 4 || output[0].sectors != 1)
    {
        return false;
    }

    st_gpt_fixture(1);
    st_gpt_protective_mbr(2, 4);
    if (partition_scan(&device, output, 4, &is_gpt) != 0 || !is_gpt)
    {
        return false;
    }

    st_gpt_fixture(1);
    st_gpt_wr32(st_gpt_image[1] + 8, 0x00020000U);
    st_gpt_seal(1);
    if (gpt_parse(&device, output, 4) != 0) return false;

    st_gpt_fixture(1);
    st_gpt_image[1][40] ^= 1;
    if (gpt_parse(&device, output, 4) != 0) return false;

    st_gpt_fixture(1);
    st_gpt_image[2][0] ^= 1;
    if (gpt_parse(&device, output, 4) != 0) return false;

    st_gpt_fixture(1);
    st_gpt_wr64(st_gpt_image[2] + 32, 5);
    st_gpt_wr64(st_gpt_image[2] + 40, 5);
    st_gpt_seal(1);
    if (gpt_parse(&device, output, 4) != 0) return false;

    st_gpt_fixture(2);
    unsigned char* second = st_gpt_image[2] + 128;
    second[0] = 2;
    st_gpt_wr64(second + 32, 4);
    st_gpt_wr64(second + 40, 4);
    st_gpt_seal(2);
    if (gpt_parse(&device, output, 4) != 0) return false;

    st_gpt_fixture(1);
    st_gpt_wr32(st_gpt_image[1] + 80, 0xFFFFFFFFU);
    st_gpt_wr32(st_gpt_image[1] + 16, 0);
    st_gpt_wr32(st_gpt_image[1] + 16, st_gpt_crc(st_gpt_image[1], 92));
    return gpt_parse(&device, output, 4) == 0;
}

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

    // An E820-reserved page must never be handed back to the allocator.
    unsigned int reserved = pmm_first_reserved_page();
    if (reserved != 0)
    {
        unsigned int free_before_reserved = free_memory_pages;
        if (!pmm_page_is_reserved(reserved))
        {
            return false;
        }
        free_page(reserved);
        if (free_memory_pages != free_before_reserved)
        {
            return false;
        }
    }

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

static bool st_read_program(
    const char* path,
    unsigned char** out_image,
    unsigned int* out_size
)
{
    VfsStat st;
    if (!vfs_stat(path, &st) || st.type != VFS_NODE_FILE ||
        st.size == 0 || st.size > 262144U)
    {
        return false;
    }

    unsigned char* image = (unsigned char*)kmalloc(st.size);
    if (image == 0)
    {
        return false;
    }

    int handle = vfs_open(path);
    if (handle < 0)
    {
        kfree(image);
        return false;
    }

    unsigned int total = 0;
    while (total < st.size)
    {
        int chunk = vfs_read(handle, image + total, st.size - total);
        if (chunk <= 0)
        {
            break;
        }
        total += (unsigned int)chunk;
    }
    vfs_close(handle);

    if (total != st.size)
    {
        kfree(image);
        return false;
    }

    *out_image = image;
    *out_size = total;
    return true;
}

static bool test_elf_loader()
{
    unsigned int free_before = free_memory_pages;

    unsigned char* image = 0;
    unsigned int size = 0;
    if (!st_read_program("/bin/hello", &image, &size))
    {
        return false;
    }

    unsigned int entry = 0;
    unsigned int image_end = 0;
    if (!elf_inspect(image, size, &entry, &image_end) ||
        entry < USER_BASE || image_end <= USER_BASE)
    {
        kfree(image);
        return false;
    }

    // Load into a throwaway address space and verify the entry mapping.
    AddressSpace* space = user_space_create(false);
    if (space == 0)
    {
        kfree(image);
        return false;
    }
    bool loaded = elf_load(space, image, size, &entry, &image_end) &&
        user_space_is_mapped(space, entry);
    user_space_release(space);

    // Corrupt magic must be rejected.
    unsigned char saved = image[0];
    image[0] = 'X';
    bool bad_rejected = !elf_inspect(image, size, 0, 0);
    image[0] = saved;

    // Truncated image must be rejected.
    bool truncated_rejected = !elf_inspect(image, 16, 0, 0);

    kfree(image);

    if (!loaded || !bad_rejected || !truncated_rejected ||
        free_memory_pages != free_before)
    {
        return false;
    }

    // Execute the real program from /bin and verify its exit status.
    if (!st_read_program("/bin/hello", &image, &size))
    {
        return false;
    }
    unsigned int pid = task_create_elf("/bin/hello", image, size);
    kfree(image);
    if (pid <= 1)
    {
        return false;
    }

    int code = -1;
    if (!task_wait(pid, &code, 3000) || code != 0)
    {
        return false;
    }
    task_sleep(20);

    // An ELF process that faults must die without leaking its address space.
    if (!st_read_program("/bin/fault", &image, &size))
    {
        return false;
    }
    pid = task_create_elf("/bin/fault", image, size);
    kfree(image);
    if (pid <= 1 || !task_wait(pid, &code, 3000) || code != -1)
    {
        return false;
    }
    task_sleep(20);

    return free_memory_pages == free_before;
}

static bool test_threads()
{
    unsigned int free_before = free_memory_pages;

    unsigned char* image = 0;
    unsigned int size = 0;
    if (!st_read_program("/bin/thread", &image, &size))
    {
        return false;
    }

    unsigned int pid = task_create_elf("/bin/thread", image, size);
    kfree(image);
    if (pid <= 1)
    {
        return false;
    }

    int code = -1;
    if (!task_wait(pid, &code, 3000) || code != 0)
    {
        return false;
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

static void st_zero_mem(void* ptr, unsigned int size)
{
    unsigned char* p = (unsigned char*)ptr;
    for (unsigned int i = 0; i < size; i++)
    {
        p[i] = 0;
    }
}

static void st_copy_str(char* dst, unsigned int max_len, const char* src)
{
    unsigned int i = 0;
    while (i < max_len && src[i] != '\0')
    {
        dst[i] = src[i];
        i++;
    }
}

static void st_write_octal(char* dst, unsigned int width, unsigned int value)
{
    if (width == 0)
    {
        return;
    }
    dst[width - 1] = '\0';
    for (int i = (int)width - 2; i >= 0; i--)
    {
        dst[i] = (char)('0' + (value & 7U));
        value >>= 3;
    }
}

static void st_finalize_ustar_header(UstarHeader* hdr)
{
    static const char magic_str[6] = {'u', 's', 't', 'a', 'r', '\0'};
    for (int i = 0; i < 6; i++)
    {
        hdr->magic[i] = magic_str[i];
    }
    hdr->version[0] = '0';
    hdr->version[1] = '0';

    unsigned int sum = ustar_header_checksum(hdr);
    st_write_octal(hdr->chksum, 7U, sum);
    hdr->chksum[7] = ' ';
}

static void st_build_synthetic_archive(unsigned char* buf, unsigned int buf_size)
{
    st_zero_mem(buf, buf_size);

    // Block 0: directory "./dir/"
    UstarHeader* h0 = (UstarHeader*)(buf + 0);
    st_copy_str(h0->name, 100U, "./dir/");
    st_write_octal(h0->mode, 8U, 0755U);
    st_write_octal(h0->size, 12U, 0U);
    h0->typeflag = '5';
    st_finalize_ustar_header(h0);

    // Block 1 + Block 2: regular file "./dir/msg.txt" (13 bytes)
    static const char msg[] = "Hello, USTAR!";
    UstarHeader* h1 = (UstarHeader*)(buf + 512);
    st_copy_str(h1->name, 100U, "./dir/msg.txt");
    st_write_octal(h1->mode, 8U, 0644U);
    st_write_octal(h1->size, 12U, 13U);
    h1->typeflag = '0';
    st_finalize_ustar_header(h1);
    for (unsigned int i = 0; i < 13U; i++)
    {
        buf[1024U + i] = (unsigned char)msg[i];
    }

    // Block 3: empty regular file "./empty.txt" (0 bytes)
    UstarHeader* h2 = (UstarHeader*)(buf + 1536);
    st_copy_str(h2->name, 100U, "./empty.txt");
    st_write_octal(h2->mode, 8U, 0644U);
    st_write_octal(h2->size, 12U, 0U);
    h2->typeflag = '0';
    st_finalize_ustar_header(h2);

    // Blocks 4 & 5 remain all-zero EOF blocks.
}

static bool test_ustar()
{
    const unsigned int arch_size = 6U * USTAR_BLOCK_SIZE;
    unsigned char* archive_buf = (unsigned char*)kmalloc(arch_size);
    if (archive_buf == 0)
    {
        return false;
    }

    st_build_synthetic_archive(archive_buf, arch_size);

    UstarArchive arch;
    if (!ustar_init(&arch, archive_buf, arch_size) ||
        !arch.valid || arch.entry_count != 3U)
    {
        kfree(archive_buf);
        return false;
    }

    // Lookup root, directory, non-empty file, and empty file.
    UstarEntryInfo info;
    if (!ustar_find(&arch, "/", &info) || info.type != USTAR_TYPE_DIR)
    {
        kfree(archive_buf);
        return false;
    }
    if (!ustar_find(&arch, "/dir", &info) || info.type != USTAR_TYPE_DIR)
    {
        kfree(archive_buf);
        return false;
    }
    if (!ustar_find(&arch, "/dir/msg.txt", &info) ||
        info.type != USTAR_TYPE_FILE || info.size != 13U || info.data == 0)
    {
        kfree(archive_buf);
        return false;
    }
    static const char expected[] = "Hello, USTAR!";
    for (unsigned int i = 0; i < 13U; i++)
    {
        if (info.data[i] != (unsigned char)expected[i])
        {
            kfree(archive_buf);
            return false;
        }
    }
    if (!ustar_find(&arch, "/empty.txt", &info) ||
        info.type != USTAR_TYPE_FILE || info.size != 0U)
    {
        kfree(archive_buf);
        return false;
    }

    // Invalid and missing lookups.
    if (ustar_find(&arch, "/missing.txt", &info) ||
        ustar_find(&arch, "dir/msg.txt", &info) ||
        ustar_find(&arch, "/dir/../dir/msg.txt", &info) ||
        ustar_find(&arch, "", &info) ||
        ustar_find(&arch, 0, &info))
    {
        kfree(archive_buf);
        return false;
    }

    // Directory listing.
    UstarDirEntry entries[8];
    if (ustar_list_dir(&arch, "/", entries, 8) != 2)
    {
        kfree(archive_buf);
        return false;
    }
    if (ustar_list_dir(&arch, "/dir", entries, 8) != 1 ||
        !string_equal(entries[0].name, "msg.txt") ||
        entries[0].type != USTAR_TYPE_FILE ||
        entries[0].size != 13U)
    {
        kfree(archive_buf);
        return false;
    }
    if (ustar_list_dir(&arch, "/dir/msg.txt", entries, 8) != -1 ||
        ustar_list_dir(&arch, "/nope", entries, 8) != -1)
    {
        kfree(archive_buf);
        return false;
    }

    // Malformed archive rejections.
    if (ustar_init(&arch, 0, 1024U) ||
        ustar_init(&arch, archive_buf, 0U) ||
        ustar_init(&arch, archive_buf, 513U))
    {
        kfree(archive_buf);
        return false;
    }

    // 1. Bad magic.
    st_build_synthetic_archive(archive_buf, arch_size);
    ((UstarHeader*)archive_buf)->magic[0] = 'X';
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 2. Bad checksum (valid magic, corrupted name byte).
    st_build_synthetic_archive(archive_buf, arch_size);
    ((UstarHeader*)archive_buf)->name[2] = 'Z';
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 3. Invalid octal digit in size (even with valid checksum).
    st_build_synthetic_archive(archive_buf, arch_size);
    UstarHeader* bad_h1 = (UstarHeader*)(archive_buf + 512);
    bad_h1->size[10] = '9';
    st_finalize_ustar_header(bad_h1);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 4. Out-of-bounds / oversized file size (valid checksum).
    st_build_synthetic_archive(archive_buf, arch_size);
    bad_h1 = (UstarHeader*)(archive_buf + 512);
    st_write_octal(bad_h1->size, 12U, 0x01000000U);
    st_finalize_ustar_header(bad_h1);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 5. Octal integer overflow (11 '7's = 0177777777777 > 32-bit max).
    st_build_synthetic_archive(archive_buf, arch_size);
    bad_h1 = (UstarHeader*)(archive_buf + 512);
    for (int i = 0; i < 11; i++)
    {
        bad_h1->size[i] = '7';
    }
    bad_h1->size[11] = '\0';
    st_finalize_ustar_header(bad_h1);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 6. Directory with non-zero size.
    st_build_synthetic_archive(archive_buf, arch_size);
    UstarHeader* bad_h0 = (UstarHeader*)archive_buf;
    st_write_octal(bad_h0->size, 12U, 512U);
    st_finalize_ustar_header(bad_h0);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 7. Unsupported typeflag.
    st_build_synthetic_archive(archive_buf, arch_size);
    bad_h1 = (UstarHeader*)(archive_buf + 512);
    bad_h1->typeflag = '9';
    st_finalize_ustar_header(bad_h1);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    // 8. Path traversal in archive header.
    st_build_synthetic_archive(archive_buf, arch_size);
    bad_h1 = (UstarHeader*)(archive_buf + 512);
    st_zero_mem(bad_h1->name, 100U);
    st_copy_str(bad_h1->name, 100U, "../evil");
    st_finalize_ustar_header(bad_h1);
    if (ustar_init(&arch, archive_buf, arch_size))
    {
        kfree(archive_buf);
        return false;
    }

    kfree(archive_buf);
    return true;
}

static bool test_vfs()
{
    // The filesystem lock must not mask interrupts while a driver holds it,
    // otherwise a slow ATA poll stalls the timer and every other IRQ.
    vfs_lock();
    bool irq_enabled = (read_eflags() & 0x200) != 0;
    vfs_unlock();
    if (!irq_enabled)
    {
        return false;
    }

    unsigned int open_before = vfs_open_count();

    // Verify expected files exist on mounted initrd.
    int h = vfs_open("/hello.txt");
    if (h < 0)
    {
        return false;
    }

    char buf[64];
    int n1 = vfs_read(h, buf, 5U);
    if (n1 != 5 || buf[0] != 'H' || buf[1] != 'e' || buf[2] != 'l' ||
        buf[3] != 'l' || buf[4] != 'o')
    {
        vfs_close(h);
        return false;
    }

    // Read until EOF and verify subsequent read returns 0.
    int total = n1;
    int chunk = 0;
    while ((chunk = vfs_read(h, buf, sizeof(buf))) > 0)
    {
        total += chunk;
    }
    if (chunk != 0 || total <= 5 || vfs_read(h, buf, sizeof(buf)) != 0)
    {
        vfs_close(h);
        return false;
    }

    // Null buffer with non-zero size must fail.
    if (vfs_read(h, 0, 4U) != -1)
    {
        vfs_close(h);
        return false;
    }

    if (vfs_close(h) != 0)
    {
        return false;
    }

    // Double close and read after close must fail.
    if (vfs_close(h) != -1 || vfs_read(h, buf, 4U) != -1)
    {
        return false;
    }

    // Invalid handles.
    if (vfs_read(-1, buf, 4U) != -1 ||
        vfs_read(VFS_MAX_OPEN_FILES, buf, 4U) != -1 ||
        vfs_close(-1) != -1 ||
        vfs_close(VFS_MAX_OPEN_FILES) != -1)
    {
        return false;
    }

    // Lookup /bin/hello and /readme.txt.
    int h_bin = vfs_open("/bin/hello");
    int h_readme = vfs_open("/readme.txt");
    if (h_bin < 0 || h_readme < 0)
    {
        if (h_bin >= 0) vfs_close(h_bin);
        if (h_readme >= 0) vfs_close(h_readme);
        return false;
    }
    vfs_close(h_bin);
    vfs_close(h_readme);

    // Invalid paths and directory open rejection.
    if (vfs_open(0) >= 0 ||
        vfs_open("") >= 0 ||
        vfs_open("hello.txt") >= 0 ||
        vfs_open("/") >= 0 ||
        vfs_open("/bin") >= 0 ||
        vfs_open("/bin/") >= 0 ||
        vfs_open("/hello.txt/") >= 0 ||
        vfs_open("/../hello.txt") >= 0 ||
        vfs_open("/nonexistent.txt") >= 0)
    {
        return false;
    }

    // Directory listing via VFS.
    VfsDirEntry entries[16];
    int root_count = vfs_readdir("/", entries, 16);
    if (root_count < 3)
    {
        return false;
    }
    bool saw_bin = false;
    bool saw_hello = false;
    bool saw_readme = false;
    for (int i = 0; i < root_count; i++)
    {
        if (string_equal(entries[i].name, "bin") &&
            entries[i].type == VFS_NODE_DIR)
        {
            saw_bin = true;
        }
        if (string_equal(entries[i].name, "hello.txt") &&
            entries[i].type == VFS_NODE_FILE)
        {
            saw_hello = true;
        }
        if (string_equal(entries[i].name, "readme.txt") &&
            entries[i].type == VFS_NODE_FILE)
        {
            saw_readme = true;
        }
    }
    if (!saw_bin || !saw_hello || !saw_readme)
    {
        return false;
    }

    int bin_count = vfs_readdir("/bin/", entries, 16);
    if (bin_count < 3)
    {
        return false;
    }
    bool saw_hello_bin = false;
    bool saw_thread_bin = false;
    bool saw_fault_bin = false;
    for (int i = 0; i < bin_count; i++)
    {
        if (entries[i].type != VFS_NODE_FILE)
        {
            return false;
        }
        if (string_equal(entries[i].name, "hello")) saw_hello_bin = true;
        if (string_equal(entries[i].name, "thread")) saw_thread_bin = true;
        if (string_equal(entries[i].name, "fault")) saw_fault_bin = true;
    }
    if (!saw_hello_bin || !saw_thread_bin || !saw_fault_bin)
    {
        return false;
    }
    if (vfs_readdir("/hello.txt", entries, 16) != -1 ||
        vfs_readdir("bin", entries, 16) != -1 ||
        vfs_readdir("/missing_dir", entries, 16) != -1)
    {
        return false;
    }

    // Isolated temporary mount to test empty file handling via VFS without
    // modifying the live root filesystem.
    const unsigned int tmp_size = 6U * USTAR_BLOCK_SIZE;
    unsigned char* tmp_buf = (unsigned char*)kmalloc(tmp_size);
    if (tmp_buf == 0)
    {
        return false;
    }
    st_build_synthetic_archive(tmp_buf, tmp_size);
    UstarArchive tmp_arch;
    if (!ustar_init(&tmp_arch, tmp_buf, tmp_size))
    {
        kfree(tmp_buf);
        return false;
    }
    if (!vfs_mount("/__st_tmp", ustar_get_vfs_ops(), &tmp_arch))
    {
        kfree(tmp_buf);
        return false;
    }

    int h_empty = vfs_open("/__st_tmp/empty.txt");
    bool empty_ok = (h_empty >= 0);
    if (empty_ok)
    {
        if (vfs_read(h_empty, buf, sizeof(buf)) != 0 ||
            vfs_read(h_empty, buf, 1U) != 0)
        {
            empty_ok = false;
        }
        if (vfs_close(h_empty) != 0)
        {
            empty_ok = false;
        }
    }

    bool unmounted = vfs_unmount("/__st_tmp");
    kfree(tmp_buf);
    if (!unmounted || !empty_ok)
    {
        return false;
    }

    return vfs_open_count() == open_before;
}

static bool test_initrd()
{
    const InitrdState* st = initrd_get_state();
    if (st == 0 || st->status != INITRD_STATUS_MOUNTED)
    {
        return false;
    }

    if (st->boot_info.magic != INITRD_INFO_MAGIC ||
        st->boot_info.version != INITRD_INFO_VERSION ||
        st->boot_info.phys_addr != INITRD_PHYS_ADDR ||
        st->boot_info.size == 0 ||
        st->boot_info.size > INITRD_MAX_SIZE ||
        !(st->boot_info.flags & INITRD_FLAG_PRESENT) ||
        (st->boot_info.flags & INITRD_FLAG_TOO_LARGE))
    {
        return false;
    }

    if (!initrd_validate_bounds(st->boot_info.phys_addr, st->boot_info.size))
    {
        return false;
    }

    // Valid maximum boundary.
    if (!initrd_validate_bounds(INITRD_PHYS_ADDR, INITRD_MAX_SIZE))
    {
        return false;
    }

    // Reject out-of-range, zero, oversized, and overflowing ranges.
    if (initrd_validate_bounds(0x100000U, 512U) ||
        initrd_validate_bounds(MEMORY_START, 512U) ||
        initrd_validate_bounds(INITRD_PHYS_ADDR, 0U) ||
        initrd_validate_bounds(INITRD_PHYS_ADDR, INITRD_MAX_SIZE + 1U) ||
        initrd_validate_bounds(0x1F0000U, 0x20000U) ||
        initrd_validate_bounds(0x180000U, 0xFFFFFF00U))
    {
        return false;
    }

    return true;
}

static bool test_pipe()
{
    unsigned int free_before = free_memory_pages;
    unsigned int before = pipe_count();

    int id = pipe_create();
    if (id < 0 || pipe_count() != before + 1 ||
        !pipe_has_readers(id) || !pipe_has_writers(id))
    {
        return false;
    }

    char message[8];
    for (unsigned int i = 0; i < sizeof(message); i++)
    {
        message[i] = 0;
    }
    if (pipe_write(id, "myos", 4) != 4 || pipe_readable(id) != 4)
    {
        pipe_close_read(id);
        pipe_close_write(id);
        return false;
    }

    char received[8];
    for (unsigned int i = 0; i < sizeof(received); i++)
    {
        received[i] = 0;
    }
    if (pipe_read(id, received, sizeof(received)) != 4 ||
        !string_equal(received, "myos") ||
        pipe_readable(id) != 0 ||
        pipe_writable(id) != PIPE_BUFFER_SIZE)
    {
        pipe_close_read(id);
        pipe_close_write(id);
        return false;
    }

    pipe_close_write(id);
    if (pipe_has_writers(id) || pipe_read(id, received, 4) != 0)
    {
        pipe_close_read(id);
        return false;
    }
    pipe_close_read(id);

    return pipe_count() == before && free_memory_pages == free_before;
}

static bool test_mqueue()
{
    unsigned int free_before = free_memory_pages;
    unsigned int before = mq_count();

    int first = mq_open("/st_queue");
    int second = mq_open("/st_queue");
    if (first < 0 || second < 0 || mq_count() != before + 1)
    {
        if (first >= 0) mq_close(first);
        if (second >= 0) mq_close(second);
        return false;
    }

    if (mq_send(first, "ping", 4) != 4 || mq_empty(second))
    {
        mq_close(first);
        mq_close(second);
        return false;
    }

    char buffer[8];
    for (unsigned int i = 0; i < sizeof(buffer); i++)
    {
        buffer[i] = 0;
    }
    if (mq_recv(second, buffer, sizeof(buffer)) != 4 ||
        !string_equal(buffer, "ping") || !mq_empty(first))
    {
        mq_close(first);
        mq_close(second);
        return false;
    }

    mq_close(first);
    mq_close(second);
    return mq_count() == before && free_memory_pages == free_before;
}

static bool test_futex()
{
    unsigned int free_before = free_memory_pages;
    unsigned int before = futex_count();

    SignalState* state = signal_state_create();
    if (state == 0)
    {
        return false;
    }
    WaitQueue* queue = futex_lookup(state, 0x1234U, true);
    if (queue == 0 || futex_count() != before + 1)
    {
        signal_state_release(state);
        return false;
    }

    // A live waiter keeps the futex allocated.
    wait_queue_add(queue, -1);
    futex_release_if_empty(state, 0x1234U);
    if (futex_count() != before + 1)
    {
        signal_state_release(state);
        return false;
    }

    wait_queue_remove(queue, -1);
    futex_release_if_empty(state, 0x1234U);
    signal_state_release(state);

    return futex_count() == before && free_memory_pages == free_before;
}

static void st_signal_worker()
{
    st_signal_result = 0;
    st_signal_done = false;

    SignalState* state = tasks[current_task].signals;
    if (state != 0)
    {
        state->wait_set |= SIGNAL_BIT(SIGUSR1);
    }
    st_signal_ready = true;

    unsigned int signal = 0;
    unsigned int spins = 0;
    while (signal == 0 && spins < 100000)
    {
        if (state != 0)
        {
            signal = signal_take_pending(state, SIGNAL_BIT(SIGUSR1));
        }
        if (signal == 0)
        {
            task_yield();
            spins++;
        }
    }

    st_signal_result = signal;
    st_signal_done = true;
    task_sleep(20);
}

static void st_fatal_worker()
{
    while (1)
    {
        task_yield();
    }
}

static bool test_signal()
{
    unsigned int free_before = free_memory_pages;

    if (signal_send(9999, SIGUSR1) != SIGNAL_INVALID ||
        !signal_is_fatal(SIGTERM) || signal_is_fatal(SIGUSR1))
    {
        return false;
    }

    st_signal_ready = false;
    st_signal_done = false;
    unsigned int pid = task_create_kernel("st_signal", st_signal_worker);
    if (pid <= 1)
    {
        return false;
    }

    unsigned int waited = 0;
    while (!st_signal_ready && waited < 500)
    {
        task_sleep(10);
        waited += 10;
    }
    if (!st_signal_ready)
    {
        task_kill(pid);
        return false;
    }
    task_sleep(10);

    if (signal_send(pid, SIGUSR1) != SIGNAL_QUEUED)
    {
        st_signal_done = true;
        task_kill(pid);
        return false;
    }

    waited = 0;
    while (!st_signal_done && waited < 1000)
    {
        task_sleep(10);
        waited += 10;
    }
    bool ok = st_signal_done && st_signal_result == (unsigned int)SIGUSR1;
    st_signal_done = true;
    if (!wait_for_pid_dead(pid, 1000))
    {
        return false;
    }
    if (!ok)
    {
        return false;
    }

    // A fatal signal with no registered waiter terminates the process.
    unsigned int fatal_pid = task_create_kernel("st_fatal", st_fatal_worker);
    if (fatal_pid <= 1)
    {
        return false;
    }
    task_sleep(20);
    if (signal_send(fatal_pid, SIGTERM) != SIGNAL_TERMINATE_OTHER ||
        !wait_for_pid_dead(fatal_pid, 1000))
    {
        return false;
    }
    task_sleep(20);

    return free_memory_pages == free_before;
}

static void st_service_worker()
{
    int queue = mq_open("/st_service");
    st_service_ready = service_register("/st_service", queue);
    while (!st_service_done)
    {
        task_yield();
    }
    mq_close(queue);
}

static bool test_service()
{
    unsigned int free_before = free_memory_pages;
    unsigned int before = service_count();

    st_service_ready = false;
    st_service_done = false;
    unsigned int pid = task_create_kernel("st_service", st_service_worker);
    if (pid <= 1)
    {
        return false;
    }

    unsigned int waited = 0;
    while (!st_service_ready && waited < 500)
    {
        task_sleep(10);
        waited += 10;
    }
    if (!st_service_ready)
    {
        st_service_done = true;
        task_kill(pid);
        return false;
    }

    unsigned int service_pid = 0;
    int queue_id = -1;
    bool found = service_lookup("/st_service", &service_pid, &queue_id);
    bool count_ok = service_count() == before + 1;

    st_service_done = true;
    bool exited = wait_for_pid_dead(pid, 1000);
    task_sleep(20);

    return found && count_ok && service_pid == pid && queue_id >= 0 &&
           exited && service_count() == before &&
           free_memory_pages == free_before;
}

static void st_info_worker()
{
    while (!st_info_done)
    {
        task_yield();
    }
}

static bool test_process_info()
{
    unsigned int free_before = free_memory_pages;

    ProcessInfo self;
    if (!task_get_process_info(0, &self) || self.pid != 0 || self.tgid != 0)
    {
        return false;
    }

    st_info_done = false;
    unsigned int pid = task_create_kernel("st_info", st_info_worker);
    if (pid <= 1)
    {
        return false;
    }

    ProcessInfo info;
    bool ok = task_get_process_info(pid, &info) &&
              info.pid == pid && info.tgid == pid &&
              info.threads >= 1 && info.state != (unsigned int)TASK_DEAD;
    if (!task_set_priority(pid, TASK_PRIORITY_HIGH))
    {
        ok = false;
    }
    int new_priority = -1;
    if (task_is_valid(task_find_by_pid(pid)))
    {
        new_priority = (int)tasks[task_find_by_pid(pid)].priority;
    }
    if (new_priority != (int)TASK_PRIORITY_HIGH)
    {
        ok = false;
    }

    st_info_done = true;
    bool exited = wait_for_pid_dead(pid, 1000);
    task_sleep(20);

    return ok && exited && free_memory_pages == free_before;
}

static void st_put16(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void st_put32(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static bool test_fat_bpb()
{
    unsigned char s[512];

    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);
    s[13] = 1;
    st_put16(s + 14, 32);
    s[16] = 2;
    st_put32(s + 32, 131072);
    st_put32(s + 36, 1100);
    st_put32(s + 44, 2);

    // Valid FAT32: partition ends exactly at the drive end.
    if (!fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;

    // Partition one sector past the drive.
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072 - 1)) return false;

    // FAT too small for cluster_count + 2.
    st_put32(s + 36, 100);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 36, 1100);

    // Layout arithmetic would overflow.
    st_put32(s + 36, 0x80000000U);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 36, 1100);

    // Root cluster outside the data region.
    st_put32(s + 44, 128842);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 44, 2);

    // FAT32 with a 16-bit total field set.
    st_put16(s + 19, 1);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put16(s + 19, 0);

    // Valid FAT16.
    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);
    s[13] = 1;
    st_put16(s + 14, 1);
    s[16] = 2;
    st_put16(s + 17, 512);
    st_put16(s + 19, 32768);
    st_put16(s + 22, 128);

    if (!fat_validate_bpb(s, 0, 32768, 32768)) return false;

    // FAT16 with a FAT too small for its clusters.
    st_put16(s + 22, 32);
    if (fat_validate_bpb(s, 0, 32768, 32768)) return false;
    st_put16(s + 22, 128);

    // FAT16-sized cluster count declared as FAT32.
    st_put16(s + 19, 0);
    st_put32(s + 32, 20032);
    st_put16(s + 17, 0);
    st_put16(s + 22, 0);
    st_put32(s + 36, 200);
    st_put32(s + 44, 2);
    if (fat_validate_bpb(s, 0, 65535, 65535)) return false;

    // FAT32-sized cluster count declared as FAT16 (32-bit total field).
    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);
    s[13] = 1;
    st_put16(s + 14, 1);
    s[16] = 2;
    st_put16(s + 17, 512);
    st_put32(s + 32, 70000);
    st_put16(s + 22, 300);
    if (fat_validate_bpb(s, 0, 70000, 70000)) return false;

    // FAT12-sized cluster count is rejected.
    st_put32(s + 32, 0);
    st_put16(s + 19, 4289);
    st_put16(s + 22, 128);
    if (fat_validate_bpb(s, 0, 32768, 32768)) return false;

    // Cluster count near the 32-bit sector limit: the capacity math
    // (clusters + 2 + entries - 1) must not wrap into acceptance.
    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);
    s[13] = 1;
    st_put16(s + 14, 32);
    s[16] = 2;
    st_put32(s + 32, 0xFFFFFFFFU);
    st_put32(s + 36, 1);
    st_put32(s + 44, 2);
    if (fat_validate_bpb(s, 0, 0xFFFFFFFFU, 0xFFFFFFFFU)) return false;

    return true;
}

static bool test_fat()
{
    if (!fat_is_mounted())
    {
        return false;
    }

    // Bounds that must be rejected before touching the drive. A 2^28 LBA
    // would otherwise alias to sector 0 because only 28 bits are sent.
    FatDiskInfo disk_info;
    unsigned char probe[512];
    if (!fat_get_disk_info(&disk_info) || disk_info.device == 0 ||
        !block_read(disk_info.device, 0, 1, probe) ||
        block_read(disk_info.device, disk_info.device->sectors, 1, probe))
    {
        return false;
    }

    // ATA recovery retries one injected failure, reports channel resets to
    // both sibling devices, and returns errors after bounded persistent faults.
    bool ata_recovery_tested = false;
    bool ata_present = false;
    // ATA keeps its own LBA28 bound and interrupt checks.
    for (int drive = 0; drive < ATA_MAX_DRIVES; drive++)
    {
        const AtaDriveInfo* info = ata_get_drive(drive);
        if (info == 0 || !info->present)
        {
            continue;
        }
        ata_present = true;
        if (!ata_read_sectors(drive, 0, 1, probe) ||
            !ata_last_transfer_irqs_enabled() ||
            ata_read_sectors(drive, 0x10000000U, 1, probe) ||
            ata_read_sectors(drive, info->size_sectors, 1, probe))
        {
            return false;
        }

        if (!ata_recovery_tested)
        {
            const volatile unsigned int* generation = ata_get_reset_gen(drive);
            if (generation == 0)
            {
                return false;
            }

            bool block_reports_generation = false;
            for (unsigned int i = 0; i < block_count(); i++)
            {
                const BlockDevice* device = block_get(i);
                if (device != 0 && device->name[0] == 'a' &&
                    device->name[1] == 't' && device->name[2] == 'a' &&
                    device->name[3] == (char)('0' + drive))
                {
                    block_reports_generation = device->reset_gen == generation;
                    break;
                }
            }
            if (!block_reports_generation)
            {
                return false;
            }

            for (int sibling = 0; sibling < ATA_MAX_DRIVES; sibling++)
            {
                const AtaDriveInfo* sibling_info = ata_get_drive(sibling);
                if (sibling_info != 0 && sibling_info->present &&
                    ata_get_reset_gen(sibling) != generation)
                {
                    return false;
                }
            }

            AtaStats before;
            AtaStats after;
            unsigned int generation_before = *generation;
            ata_get_stats(&before);
            ata_test_fail_next(1);
            bool recovered = ata_read_sectors(drive, 0, 1, probe);
            ata_test_fail_next(0);
            ata_get_stats(&after);
            if (!recovered || after.retries != before.retries + 1 ||
                after.resets != before.resets + 1 ||
                *generation != generation_before + 1)
            {
                return false;
            }

            before = after;
            ata_test_fail_next(ATA_MAX_RETRIES + 1);
            bool persistent_failed = !ata_read_sectors(drive, 0, 1, probe);
            ata_test_fail_next(0);
            ata_get_stats(&after);
            if (!persistent_failed || after.retries <= before.retries ||
                after.resets <= before.resets ||
                after.io_errors != before.io_errors + 1)
            {
                return false;
            }
            ata_recovery_tested = true;
        }
    }

    if (ata_present && !ata_recovery_tested)
    {
        return false;
    }

    bool ahci_recovery_tested = false;
    bool ahci_present = false;
    for (unsigned int i = 0; i < block_count(); i++)
    {
        const BlockDevice* device = block_get(i);
        if (device == 0 || device->name[0] != 'a' ||
            device->name[1] != 'h' || device->name[2] != 'c' ||
            device->name[3] != 'i')
        {
            continue;
        }
        ahci_present = true;
        if (device->reset_gen == 0)
        {
            return false;
        }

        AhciStats before;
        AhciStats after;
        unsigned int generation_before = *device->reset_gen;
        ahci_get_stats(&before);
        ahci_test_fail_next(1);
        bool recovered = block_read(device, 0, 1, probe);
        ahci_test_fail_next(0);
        ahci_get_stats(&after);
        if (!recovered || after.retries != before.retries + 1 ||
            after.resets != before.resets + 1 ||
            *device->reset_gen != generation_before + 1)
        {
            return false;
        }

        before = after;
        ahci_test_fail_next(AHCI_MAX_RETRIES + 1);
        bool persistent_failed = !block_read(device, 0, 1, probe);
        ahci_test_fail_next(0);
        ahci_get_stats(&after);
        if (!persistent_failed || after.retries <= before.retries ||
            after.resets <= before.resets ||
            after.io_errors != before.io_errors + 1)
        {
            return false;
        }
        ahci_recovery_tested = true;
        break;
    }
    if (ahci_present && !ahci_recovery_tested)
    {
        return false;
    }

    const char* path = "/disk/SELFTEST.TXT";
    const char* dir = "/disk/TESTDIR";
    const char content[] = "FAT_SELFTEST_OK";
    const unsigned int length = sizeof(content) - 1;

    // A leftover from an interrupted run must not fail this one.
    vfs_unlink(dir);
    vfs_unlink(path);

    FatDiskInfo before;
    if (!fat_get_disk_info(&before))
    {
        return false;
    }

    bool ok = vfs_write_file(path, content, length);

    FatDiskInfo after;
    if (!fat_get_disk_info(&after) || after.free_bytes >= before.free_bytes)
    {
        ok = false;
    }

    VfsStat stat;
    if (!ok || !vfs_stat(path, &stat) ||
        stat.type != VFS_NODE_FILE || stat.size != length)
    {
        ok = false;
    }

    if (ok)
    {
        int handle = vfs_open(path);
        if (handle < 0)
        {
            ok = false;
        }
        else
        {
            char buffer[32];
            int bytes = vfs_read(handle, buffer, sizeof(buffer));
            vfs_close(handle);

            if (bytes != (int)length)
            {
                ok = false;
            }
            else
            {
                for (unsigned int i = 0; i < length; i++)
                {
                    if (buffer[i] != content[i])
                    {
                        ok = false;
                        break;
                    }
                }
            }
        }
    }

    if (!vfs_mkdir(dir))
    {
        ok = false;
    }
    if (!vfs_stat(dir, &stat) || stat.type != VFS_NODE_DIR)
    {
        ok = false;
    }
    if (!vfs_unlink(dir))
    {
        ok = false;
    }

    if (!vfs_unlink(path))
    {
        ok = false;
    }
    if (vfs_stat(path, &stat))
    {
        ok = false;
    }

    FatDiskInfo final_info;
    if (!fat_get_disk_info(&final_info) ||
        final_info.free_bytes < before.free_bytes)
    {
        ok = false;
    }

    if (!test_fat_bpb())
    {
        ok = false;
    }

    const char* fail_path = "/disk/FAILLINK.BIN";
    unsigned int big_size = disk_info.cluster_bytes * 2;
    unsigned char* big = (unsigned char*)kmalloc(big_size);
    if (big == 0)
    {
        ok = false;
    }
    else
    {
        for (unsigned int i = 0; i < big_size; i++)
        {
            big[i] = (unsigned char)('A' + (i % 26));
        }
    }
    vfs_unlink(fail_path);

    FatDiskInfo fail_before;
    if (!fat_get_disk_info(&fail_before))
    {
        ok = false;
    }

    // Fail the very first FAT write: allocation fails outright.
    fat_test_fail_write_after(0);
    bool wrote = big != 0 && vfs_write_file(fail_path, big, big_size);
    fat_test_fail_write_after(0xFFFFFFFFU);
    FatDiskInfo fail_after;
    if (!fat_get_disk_info(&fail_after) ||
        wrote || fail_after.free_bytes != fail_before.free_bytes ||
        vfs_stat(fail_path, &stat))
    {
        ok = false;
    }

    // Fail the link write (3rd FAT write: A=EOC, B=EOC, then A->B), so both
    // clusters are allocated and the link rollback branch runs.
    fat_test_fail_write_after(2);
    wrote = big != 0 && vfs_write_file(fail_path, big, big_size);
    fat_test_fail_write_after(0xFFFFFFFFU);
    if (!fat_get_disk_info(&fail_after) ||
        wrote || fail_after.free_bytes != fail_before.free_bytes ||
        vfs_stat(fail_path, &stat))
    {
        ok = false;
    }

    kfree(big);

    return ok;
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
    bool run_elf = run_all || string_equal(target, "elf");
    bool run_input = run_all || string_equal(target, "input");
    bool run_fs = run_all || string_equal(target, "fs");
    bool run_ipc = run_all || string_equal(target, "ipc");

    if (!run_mem && !run_sched && !run_user && !run_elf &&
        !run_input && !run_fs && !run_ipc)
    {
        print(vga, cursor_x, cursor_y,
              "\nUsage: selftest [all|mem|sched|user|elf|input|fs|ipc]\n", COLOR_RED);
        return false;
    }

    print(vga, cursor_x, cursor_y, "\nRunning MyOS v3.0.0 self-tests...\n", COLOR_CYAN);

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

    if (run_elf)
    {
        bool elf_ok = test_elf_loader();
        st_report(vga, cursor_x, cursor_y, "ELF", elf_ok);
        bool thread_ok = test_threads();
        st_report(vga, cursor_x, cursor_y, "THREAD", thread_ok);
        all_ok = all_ok && elf_ok && thread_ok;
    }

    if (run_input)
    {
        bool input_ok = test_input_and_irq();
        st_report(vga, cursor_x, cursor_y, "INPUT_IRQ", input_ok);
        all_ok = all_ok && input_ok;
    }

    if (run_ipc)
    {
        bool pipe_ok = test_pipe();
        st_report(vga, cursor_x, cursor_y, "PIPE", pipe_ok);
        bool mq_ok = test_mqueue();
        st_report(vga, cursor_x, cursor_y, "MQUEUE", mq_ok);
        bool futex_ok = test_futex();
        st_report(vga, cursor_x, cursor_y, "FUTEX", futex_ok);
        bool signal_ok = test_signal();
        st_report(vga, cursor_x, cursor_y, "SIGNAL", signal_ok);
        bool service_ok = test_service();
        st_report(vga, cursor_x, cursor_y, "SERVICE", service_ok);
        bool proc_ok = test_process_info();
        st_report(vga, cursor_x, cursor_y, "PROCINFO", proc_ok);
        all_ok = all_ok && pipe_ok && mq_ok && futex_ok &&
                 signal_ok && service_ok && proc_ok;
    }

    if (run_fs)
    {
        bool gpt_ok = test_gpt_validation();
        st_report(vga, cursor_x, cursor_y, "GPT", gpt_ok);
        bool ustar_ok = test_ustar();
        st_report(vga, cursor_x, cursor_y, "USTAR", ustar_ok);
        bool vfs_ok = test_vfs();
        st_report(vga, cursor_x, cursor_y, "VFS", vfs_ok);
        bool initrd_ok = test_initrd();
        st_report(vga, cursor_x, cursor_y, "INITRD", initrd_ok);
        all_ok = all_ok && gpt_ok && ustar_ok && vfs_ok && initrd_ok;

        if (fat_is_mounted())
        {
            bool fat_ok = test_fat();
            st_report(vga, cursor_x, cursor_y, "FAT", fat_ok);
            all_ok = all_ok && fat_ok;
        }
        else
        {
            print(vga, cursor_x, cursor_y,
                  "[TEST] FAT: SKIP (no disk)\n", COLOR_YELLOW);
        }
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
