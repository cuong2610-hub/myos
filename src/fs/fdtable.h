#pragma once

#include "kernel/config.h"

// ============================================================
// Per-process file descriptors
//
// Threads in one process share a FileTable. The table is reference counted
// so the last thread to exit closes every descriptor and releases the
// underlying VFS handles and pipe ends.
// ============================================================

struct FileTable;

enum FdType
{
    FD_FREE = 0,
    FD_CONSOLE_IN,
    FD_CONSOLE_OUT,
    FD_VFS,
    FD_PIPE_READ,
    FD_PIPE_WRITE,
    FD_MQUEUE
};

struct FileDescriptor
{
    FdType type;
    int handle;
};

struct FileTable
{
    unsigned int refs;
    FileDescriptor entries[MAX_PROCESS_FDS];
};

FileTable* file_table_create();
void file_table_add_ref(FileTable* table);
void file_table_release(FileTable* table);

int file_table_alloc(FileTable* table, FdType type, int handle);
int file_table_close(FileTable* table, int fd);
FileDescriptor* file_table_get(FileTable* table, int fd);
unsigned int file_table_open_count(FileTable* table);
