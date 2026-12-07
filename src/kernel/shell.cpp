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
#include "fs/vfs.h"
#include "fs/initrd.h"
#include "fs/fat.h"
#include "drivers/ata.h"
#include "drivers/ahci.h"
#include "lib/string.h"
#include "user/demo.h"

static bool resolve_shell_path(
    const char* raw_arg,
    char* out_path,
    unsigned int out_size
)
{
    if (raw_arg == 0 || out_path == 0 || out_size < 2U)
    {
        return false;
    }

    unsigned int start = 0;
    while (raw_arg[start] == ' ')
    {
        start++;
    }

    unsigned int end = start;
    while (raw_arg[end] != '\0')
    {
        end++;
    }
    while (end > start && raw_arg[end - 1] == ' ')
    {
        end--;
    }

    unsigned int len = end - start;
    if (len == 0)
    {
        return false;
    }

    unsigned int pos = 0;
    if (raw_arg[start] != '/')
    {
        out_path[pos++] = '/';
    }

    if (pos + len >= out_size)
    {
        return false;
    }

    for (unsigned int i = 0; i < len; i++)
    {
        out_path[pos++] = raw_arg[start + i];
    }
    out_path[pos] = '\0';
    return true;
}

static void shell_cmd_ls(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    char path[VFS_MAX_PATH];
    if (string_equal(command, "ls") ||
        !resolve_shell_path(command + 3, path, VFS_MAX_PATH))
    {
        path[0] = '/';
        path[1] = '\0';
    }

    VfsDirEntry entries[VFS_MAX_DIR_ENTRIES];
    int count = vfs_readdir(path, entries, VFS_MAX_DIR_ENTRIES);
    if (count < 0)
    {
        VfsStat st;
        if (vfs_stat(path, &st) && st.type == VFS_NODE_FILE)
        {
            print(vga, cursor_x, cursor_y, "\nls: '", COLOR_RED);
            print(vga, cursor_x, cursor_y, path, COLOR_RED);
            print(vga, cursor_x, cursor_y, "': not a directory\n", COLOR_RED);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "\nls: '", COLOR_RED);
            print(vga, cursor_x, cursor_y, path, COLOR_RED);
            print(vga, cursor_x, cursor_y, "': no such directory\n", COLOR_RED);
        }
        return;
    }

    if (count == 0)
    {
        print(vga, cursor_x, cursor_y, "\n(empty)\n", COLOR_YELLOW);
        return;
    }

    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
    for (int i = 0; i < count; i++)
    {
        if (entries[i].type == VFS_NODE_DIR)
        {
            print(vga, cursor_x, cursor_y, "<DIR>   ", COLOR_CYAN);
            print(vga, cursor_x, cursor_y, "        ", COLOR_WHITE);
            print(vga, cursor_x, cursor_y, entries[i].name, COLOR_CYAN);
            print(vga, cursor_x, cursor_y, "/\n", COLOR_CYAN);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "<FILE>  ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, entries[i].size, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, " B  ", COLOR_WHITE);
            print(vga, cursor_x, cursor_y, entries[i].name, COLOR_WHITE);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
    }
}

static void shell_cmd_cat(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    char path[VFS_MAX_PATH];
    if (string_equal(command, "cat") ||
        !resolve_shell_path(command + 4, path, VFS_MAX_PATH))
    {
        print(vga, cursor_x, cursor_y, "\nUsage: cat <path>\n", COLOR_RED);
        return;
    }

    int handle = vfs_open(path);
    if (handle < 0)
    {
        VfsStat st;
        if (vfs_stat(path, &st) && st.type == VFS_NODE_DIR)
        {
            print(vga, cursor_x, cursor_y, "\ncat: '", COLOR_RED);
            print(vga, cursor_x, cursor_y, path, COLOR_RED);
            print(vga, cursor_x, cursor_y, "': is a directory\n", COLOR_RED);
        }
        else
        {
            print(vga, cursor_x, cursor_y, "\ncat: '", COLOR_RED);
            print(vga, cursor_x, cursor_y, path, COLOR_RED);
            print(vga, cursor_x, cursor_y, "': file not found\n", COLOR_RED);
        }
        return;
    }

    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
    char buf[256];
    int bytes_read = 0;
    char last_char = '\n';
    while ((bytes_read = vfs_read(handle, buf, sizeof(buf))) > 0)
    {
        for (int i = 0; i < bytes_read; i++)
        {
            unsigned char ch = (unsigned char)buf[i];
            if (ch == '\r')
            {
                continue;
            }
            if (ch == '\n' || ch == '\t' || (ch >= 0x20 && ch <= 0x7E))
            {
                put_char(vga, cursor_x, cursor_y, (char)ch, COLOR_WHITE);
                last_char = (char)ch;
            }
            else
            {
                put_char(vga, cursor_x, cursor_y, '.', COLOR_WHITE);
                last_char = '.';
            }
        }
    }

    if (bytes_read < 0)
    {
        print(vga, cursor_x, cursor_y, "\ncat: read error\n", COLOR_RED);
    }
    else if (last_char != '\n')
    {
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
    }

    vfs_close(handle);
}

static void shell_cmd_exec(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* raw_path,
    bool wait_for_exit
)
{
    char path[VFS_MAX_PATH];
    if (!resolve_shell_path(raw_path, path, VFS_MAX_PATH))
    {
        print(vga, cursor_x, cursor_y,
              "\nUsage: exec <path>\n", COLOR_RED);
        return;
    }

    VfsStat st;
    if (!vfs_stat(path, &st) || st.type != VFS_NODE_FILE)
    {
        print(vga, cursor_x, cursor_y, "\nexec: '", COLOR_RED);
        print(vga, cursor_x, cursor_y, path, COLOR_RED);
        print(vga, cursor_x, cursor_y, "': no such executable\n", COLOR_RED);
        return;
    }
    if (st.size == 0 || st.size > 262144U)
    {
        print(vga, cursor_x, cursor_y,
              "\nexec: invalid executable size\n", COLOR_RED);
        return;
    }

    unsigned char* image = (unsigned char*)kmalloc(st.size);
    if (image == 0)
    {
        print(vga, cursor_x, cursor_y,
              "\nexec: out of memory\n", COLOR_RED);
        return;
    }

    int handle = vfs_open(path);
    if (handle < 0)
    {
        kfree(image);
        print(vga, cursor_x, cursor_y,
              "\nexec: cannot open executable\n", COLOR_RED);
        return;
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
        print(vga, cursor_x, cursor_y,
              "\nexec: short read\n", COLOR_RED);
        return;
    }

    unsigned int pid = task_create_elf(path, image, total);
    kfree(image);

    if (pid == 0)
    {
        print(vga, cursor_x, cursor_y,
              "\nexec: not a valid ELF32 executable\n", COLOR_RED);
        return;
    }

    print(vga, cursor_x, cursor_y, "\nStarted PID ", COLOR_GREEN);
    print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ": ", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, path, COLOR_CYAN);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    if (wait_for_exit)
    {
        int code = 0;
        if (task_wait(pid, &code, 5000))
        {
            print(vga, cursor_x, cursor_y, "[exit ", COLOR_GREEN);
            if (code < 0)
            {
                put_char(vga, cursor_x, cursor_y, '-', COLOR_YELLOW);
                print_number(vga, cursor_x, cursor_y,
                             (unsigned int)(-code), COLOR_YELLOW);
            }
            else
            {
                print_number(vga, cursor_x, cursor_y,
                             (unsigned int)code, COLOR_YELLOW);
            }
            print(vga, cursor_x, cursor_y, "]\n", COLOR_GREEN);
        }
        else
        {
            print(vga, cursor_x, cursor_y,
                  "[timeout waiting for process]\n", COLOR_RED);
        }
    }
}

static void shell_cmd_fsinfo(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y
)
{
    const InitrdState* st = initrd_get_state();

    print(vga, cursor_x, cursor_y, "\nFilesystem & Initrd Info\n", COLOR_CYAN);

    print(vga, cursor_x, cursor_y, "Initrd status : ", COLOR_WHITE);
    print(
        vga,
        cursor_x,
        cursor_y,
        initrd_status_string(st->status),
        st->status == INITRD_STATUS_MOUNTED ? COLOR_GREEN : COLOR_RED
    );
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    print(vga, cursor_x, cursor_y, "BootInfo addr : ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, INITRD_INFO_ADDR, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    print(vga, cursor_x, cursor_y, "Phys address  : ", COLOR_WHITE);
    print_hex(vga, cursor_x, cursor_y, st->boot_info.phys_addr, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    print(vga, cursor_x, cursor_y, "Initrd size   : ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, st->boot_info.size, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " / ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, st->boot_info.max_size, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " bytes\n", COLOR_WHITE);

    print(vga, cursor_x, cursor_y, "VFS mounts    : ", COLOR_WHITE);
    unsigned int mcount = vfs_mount_count();
    print_number(vga, cursor_x, cursor_y, mcount, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    for (unsigned int i = 0; i < mcount; i++)
    {
        VfsFsInfo info;
        if (vfs_get_mount_info(i, &info))
        {
            print(vga, cursor_x, cursor_y, "  ", COLOR_WHITE);
            print(vga, cursor_x, cursor_y, info.mount_point, COLOR_CYAN);
            print(vga, cursor_x, cursor_y, " -> ", COLOR_WHITE);
            print(vga, cursor_x, cursor_y, info.fs_type, COLOR_GREEN);
            print(vga, cursor_x, cursor_y, " (", COLOR_WHITE);
            print_number(vga, cursor_x, cursor_y, info.entry_count, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, " entries, ", COLOR_WHITE);
            print_number(vga, cursor_x, cursor_y, info.total_bytes, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, " bytes)\n", COLOR_WHITE);
        }
    }

    print(vga, cursor_x, cursor_y, "Open handles  : ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, vfs_open_count(), COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " / ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, VFS_MAX_OPEN_FILES, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
}

static void shell_cmd_disk(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y
)
{
    print(vga, cursor_x, cursor_y, "\nATA & Disk Info\n", COLOR_CYAN);

    for (int i = 0; i < ATA_MAX_DRIVES; i++)
    {
        const AtaDriveInfo* drive = ata_get_drive(i);
        if (drive == 0 || !drive->present)
        {
            continue;
        }

        print(vga, cursor_x, cursor_y, "  hd", COLOR_WHITE);
        print_number(vga, cursor_x, cursor_y, (unsigned int)i, COLOR_YELLOW);
        print(vga, cursor_x, cursor_y, ": ", COLOR_WHITE);
        print(vga, cursor_x, cursor_y, drive->model, COLOR_GREEN);
        print(vga, cursor_x, cursor_y, " (", COLOR_WHITE);
        print_number(
            vga, cursor_x, cursor_y,
            drive->size_sectors / 2048, COLOR_YELLOW
        );
        print(vga, cursor_x, cursor_y, " MiB)\n", COLOR_WHITE);
    }

    AtaStats ata_stats;
    ata_get_stats(&ata_stats);
    print(vga, cursor_x, cursor_y, "ATA recovery: retries ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ata_stats.retries, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", resets ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ata_stats.resets, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", reset failures ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ata_stats.reset_failures, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", I/O errors ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ata_stats.io_errors, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    AhciStats ahci_stats;
    ahci_get_stats(&ahci_stats);
    print(vga, cursor_x, cursor_y, "AHCI recovery: retries ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ahci_stats.retries, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", resets ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ahci_stats.resets, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", reset failures ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ahci_stats.reset_failures, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, ", I/O errors ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, ahci_stats.io_errors, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);

    FatDiskInfo info;
    if (!fat_get_disk_info(&info))
    {
        print(vga, cursor_x, cursor_y, "FAT: ", COLOR_WHITE);
        print(
            vga, cursor_x, cursor_y,
            fat_status_string(fat_get_status()), COLOR_RED
        );
        print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        return;
    }

    print(vga, cursor_x, cursor_y,
          info.is_fat32 ? "FAT32 mounted at /disk\n" : "FAT16 mounted at /disk\n",
          COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "  type       : ", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, info.is_fat32 ? "FAT32\n" : "FAT16\n", COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "  device     : ", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, info.device_name, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n  table      : ", COLOR_WHITE);
    print(vga, cursor_x, cursor_y, info.gpt ? "GPT\n" : "MBR\n", COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "  partition  : LBA ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, info.part_lba, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, "\n  size       : ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, info.total_sectors / 2, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " KiB, cluster ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, info.cluster_bytes, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " B\n  free       : ", COLOR_WHITE);
    print_number(vga, cursor_x, cursor_y, info.free_bytes, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " bytes\n", COLOR_WHITE);
}

static bool shell_split_mkfile(
    const char* command,
    char* path,
    unsigned int path_size,
    const char*& text
)
{
    if (!string_starts_with(command, "mkfile "))
    {
        return false;
    }

    const char* p = command + 7;
    while (*p == ' ')
    {
        p++;
    }

    unsigned int len = 0;
    while (*p != '\0' && *p != ' ')
    {
        if (len + 1 >= path_size)
        {
            return false;
        }
        path[len++] = *p++;
    }
    path[len] = '\0';

    while (*p == ' ')
    {
        p++;
    }
    text = p;

    return len > 0;
}

static void shell_cmd_mkfile(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    char token[VFS_MAX_PATH];
    const char* text = 0;

    if (!shell_split_mkfile(command, token, VFS_MAX_PATH, text))
    {
        print(vga, cursor_x, cursor_y,
              "\nUsage: mkfile <path> [text]\n", COLOR_RED);
        return;
    }

    char path[VFS_MAX_PATH];
    if (!resolve_shell_path(token, path, VFS_MAX_PATH))
    {
        print(vga, cursor_x, cursor_y, "\nmkfile: bad path\n", COLOR_RED);
        return;
    }

    unsigned int size = 0;
    while (text[size] != '\0')
    {
        size++;
    }

    if (!vfs_write_file(path, text, size))
    {
        print(vga, cursor_x, cursor_y, "\nmkfile: '", COLOR_RED);
        print(vga, cursor_x, cursor_y, path, COLOR_RED);
        print(vga, cursor_x, cursor_y, "': write failed\n", COLOR_RED);
        return;
    }

    print(vga, cursor_x, cursor_y, "\nWrote ", COLOR_GREEN);
    print_number(vga, cursor_x, cursor_y, size, COLOR_YELLOW);
    print(vga, cursor_x, cursor_y, " bytes to ", COLOR_GREEN);
    print(vga, cursor_x, cursor_y, path, COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
}

static void shell_cmd_unlink(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    char path[VFS_MAX_PATH];
    if (!string_starts_with(command, "rm ") ||
        !resolve_shell_path(command + 3, path, VFS_MAX_PATH))
    {
        print(vga, cursor_x, cursor_y, "\nUsage: rm <path>\n", COLOR_RED);
        return;
    }

    if (!vfs_unlink(path))
    {
        print(vga, cursor_x, cursor_y, "\nrm: '", COLOR_RED);
        print(vga, cursor_x, cursor_y, path, COLOR_RED);
        print(vga, cursor_x, cursor_y, "': cannot remove\n", COLOR_RED);
        return;
    }

    print(vga, cursor_x, cursor_y, "\nRemoved ", COLOR_GREEN);
    print(vga, cursor_x, cursor_y, path, COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
}

static void shell_cmd_mkdir(
    volatile unsigned char* vga,
    int& cursor_x,
    int& cursor_y,
    const char* command
)
{
    char path[VFS_MAX_PATH];
    if (!string_starts_with(command, "mkdir ") ||
        !resolve_shell_path(command + 6, path, VFS_MAX_PATH))
    {
        print(vga, cursor_x, cursor_y, "\nUsage: mkdir <path>\n", COLOR_RED);
        return;
    }

    if (!vfs_mkdir(path))
    {
        print(vga, cursor_x, cursor_y, "\nmkdir: '", COLOR_RED);
        print(vga, cursor_x, cursor_y, path, COLOR_RED);
        print(vga, cursor_x, cursor_y, "': cannot create\n", COLOR_RED);
        return;
    }

    print(vga, cursor_x, cursor_y, "\nCreated directory ", COLOR_GREEN);
    print(vga, cursor_x, cursor_y, path, COLOR_GREEN);
    print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
}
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
            "  usertest Run embedded Ring 3 demo\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  exec <f> Run an ELF32 program and wait\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  spawn <f> Run an ELF32 program in background\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  wait <n> Wait for a PID to exit\n",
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
            "  ls [dir] List directory contents\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  cat <f>  Display file contents\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  fsinfo Show initrd & VFS status\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  disk   Show ATA drives & FAT volume\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mkfile Write a file: mkfile <path> [text]\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  mkdir  Create a directory\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "  rm     Remove a file or empty directory\n",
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
            "\nMyOS v3.0.0\n",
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

        print(
            vga,
            cursor_x,
            cursor_y,
            "Initrd + USTAR VFS enabled.\n",
            COLOR_WHITE
        );

        print(
            vga,
            cursor_x,
            cursor_y,
            "ELF32 loader + Ring 3 userland + threads enabled.\n",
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
            "\nMyOS kernel v3.0.0\n",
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

    if (string_starts_with(command, "exec "))
    {
        shell_cmd_exec(vga, cursor_x, cursor_y, command + 5, true);
        return;
    }

    if (string_starts_with(command, "spawn "))
    {
        shell_cmd_exec(vga, cursor_x, cursor_y, command + 6, false);
        return;
    }

    if (string_starts_with(command, "run /"))
    {
        shell_cmd_exec(vga, cursor_x, cursor_y, command + 4, true);
        return;
    }

    if (string_starts_with(command, "wait "))
    {
        unsigned int pid = 0;
        if (!parse_decimal_argument(command, "wait ", pid))
        {
            print(vga, cursor_x, cursor_y,
                  "\nUsage: wait <pid>\n", COLOR_RED);
            return;
        }
        int code = 0;
        if (task_wait(pid, &code, 5000))
        {
            print(vga, cursor_x, cursor_y, "\nPID ", COLOR_GREEN);
            print_number(vga, cursor_x, cursor_y, pid, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, " exited with ", COLOR_WHITE);
            print_number(vga, cursor_x, cursor_y, (unsigned int)code, COLOR_YELLOW);
            print(vga, cursor_x, cursor_y, "\n", COLOR_WHITE);
        }
        else
        {
            print(vga, cursor_x, cursor_y,
                  "\nTimed out waiting for PID.\n", COLOR_RED);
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

    if (string_equal(command, "ls") || string_starts_with(command, "ls "))
    {
        shell_cmd_ls(vga, cursor_x, cursor_y, command);
        return;
    }

    if (string_equal(command, "cat") || string_starts_with(command, "cat "))
    {
        shell_cmd_cat(vga, cursor_x, cursor_y, command);
        return;
    }

    if (string_equal(command, "fsinfo"))
    {
        shell_cmd_fsinfo(vga, cursor_x, cursor_y);
        return;
    }

    if (string_equal(command, "disk"))
    {
        shell_cmd_disk(vga, cursor_x, cursor_y);
        return;
    }

    if (string_starts_with(command, "mkfile "))
    {
        shell_cmd_mkfile(vga, cursor_x, cursor_y, command);
        return;
    }

    if (string_starts_with(command, "rm "))
    {
        shell_cmd_unlink(vga, cursor_x, cursor_y, command);
        return;
    }

    if (string_starts_with(command, "mkdir "))
    {
        shell_cmd_mkdir(vga, cursor_x, cursor_y, command);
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


