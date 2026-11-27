#pragma once

#include "kernel/config.h"
#include "fs/ustar.h"
#include "fs/vfs.h"

enum InitrdStatus
{
    INITRD_STATUS_NONE = 0,
    INITRD_STATUS_MOUNTED,
    INITRD_STATUS_MISSING,
    INITRD_STATUS_TOO_LARGE,
    INITRD_STATUS_BAD_BOOT_INFO,
    INITRD_STATUS_INVALID_BOUNDS,
    INITRD_STATUS_BAD_ARCHIVE,
    INITRD_STATUS_MOUNT_FAILED
};

struct InitrdState
{
    InitrdStatus status;
    InitrdBootInfo boot_info;
    UstarArchive archive;
};

bool initrd_validate_bounds(unsigned int phys_addr, unsigned int size);
bool init_initrd_vfs();
const InitrdState* initrd_get_state();
const char* initrd_status_string(InitrdStatus status);
const VfsFilesystemOps* ustar_get_vfs_ops();
