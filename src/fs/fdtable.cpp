#include "fs/fdtable.h"
#include "fs/vfs.h"
#include "ipc/mqueue.h"
#include "ipc/pipe.h"
#include "mm/heap.h"

// ============================================================
// Per-process file descriptors
// ============================================================

static void entry_reset(FileDescriptor* entry)
{
    entry->type = FD_FREE;
    entry->handle = -1;
}

FileTable* file_table_create()
{
    FileTable* table = (FileTable*)kmalloc(sizeof(FileTable));
    if (table == 0)
    {
        return 0;
    }

    table->refs = 1;
    for (unsigned int i = 0; i < MAX_PROCESS_FDS; i++)
    {
        entry_reset(&table->entries[i]);
    }

    // Standard descriptors: keyboard input and console output.
    table->entries[0].type = FD_CONSOLE_IN;
    table->entries[1].type = FD_CONSOLE_OUT;
    table->entries[2].type = FD_CONSOLE_OUT;
    return table;
}

void file_table_add_ref(FileTable* table)
{
    if (table != 0)
    {
        table->refs++;
    }
}

static void entry_close(FileDescriptor* entry)
{
    if (entry->type == FD_VFS)
    {
        vfs_close(entry->handle);
    }
    else if (entry->type == FD_PIPE_READ)
    {
        pipe_close_read(entry->handle);
    }
    else if (entry->type == FD_PIPE_WRITE)
    {
        pipe_close_write(entry->handle);
    }
    else if (entry->type == FD_MQUEUE)
    {
        mq_close(entry->handle);
    }
    entry_reset(entry);
}

void file_table_release(FileTable* table)
{
    if (table == 0)
    {
        return;
    }
    if (table->refs > 0)
    {
        table->refs--;
    }
    if (table->refs != 0)
    {
        return;
    }

    for (unsigned int i = 0; i < MAX_PROCESS_FDS; i++)
    {
        entry_close(&table->entries[i]);
    }
    kfree(table);
}

int file_table_alloc(FileTable* table, FdType type, int handle)
{
    if (table == 0)
    {
        return -1;
    }
    for (unsigned int i = 0; i < MAX_PROCESS_FDS; i++)
    {
        if (table->entries[i].type == FD_FREE)
        {
            table->entries[i].type = type;
            table->entries[i].handle = handle;
            return (int)i;
        }
    }
    return -1;
}

int file_table_close(FileTable* table, int fd)
{
    if (table == 0 || fd < 0 || fd >= MAX_PROCESS_FDS)
    {
        return -1;
    }
    FileDescriptor* entry = &table->entries[fd];
    if (entry->type == FD_FREE)
    {
        return -1;
    }
    entry_close(entry);
    return 0;
}

FileDescriptor* file_table_get(FileTable* table, int fd)
{
    if (table == 0 || fd < 0 || fd >= MAX_PROCESS_FDS)
    {
        return 0;
    }
    if (table->entries[fd].type == FD_FREE)
    {
        return 0;
    }
    return &table->entries[fd];
}

unsigned int file_table_open_count(FileTable* table)
{
    if (table == 0)
    {
        return 0;
    }
    unsigned int count = 0;
    for (unsigned int i = 0; i < MAX_PROCESS_FDS; i++)
    {
        if (table->entries[i].type != FD_FREE)
        {
            count++;
        }
    }
    return count;
}
