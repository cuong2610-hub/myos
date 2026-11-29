#include "fs/initrd.h"
#include "mm/pmm.h"
#include "lib/string.h"

namespace
{

InitrdState initrd_state;

bool ustar_vfs_open(void* fs_ctx, const char* rel_path, VfsFile* file)
{
    const UstarArchive* archive = (const UstarArchive*)fs_ctx;
    if (archive == 0 || !archive->valid || rel_path == 0 || file == 0)
    {
        return false;
    }

    UstarEntryInfo info;
    if (!ustar_find(archive, rel_path, &info))
    {
        return false;
    }
    if (info.type != USTAR_TYPE_FILE)
    {
        return false;
    }

    file->size = info.size;
    file->offset = 0;
    file->fs_ptr = info.data;
    return true;
}

int ustar_vfs_read(void* fs_ctx, VfsFile* file, void* buffer, unsigned int size)
{
    (void)fs_ctx;
    if (file == 0 || buffer == 0)
    {
        return -1;
    }

    if (file->offset >= file->size || size == 0)
    {
        return 0;
    }

    unsigned int remaining = file->size - file->offset;
    unsigned int to_copy = (size < remaining) ? size : remaining;
    const unsigned char* src = (const unsigned char*)file->fs_ptr + file->offset;
    unsigned char* dst = (unsigned char*)buffer;

    for (unsigned int i = 0; i < to_copy; i++)
    {
        dst[i] = src[i];
    }

    file->offset += to_copy;
    return (int)to_copy;
}

void ustar_vfs_close(void* fs_ctx, VfsFile* file)
{
    (void)fs_ctx;
    (void)file;
}

bool ustar_vfs_stat(void* fs_ctx, const char* rel_path, VfsStat* out_stat)
{
    const UstarArchive* archive = (const UstarArchive*)fs_ctx;
    if (archive == 0 || !archive->valid || rel_path == 0 || out_stat == 0)
    {
        return false;
    }

    UstarEntryInfo info;
    if (!ustar_find(archive, rel_path, &info))
    {
        return false;
    }

    out_stat->type = (info.type == USTAR_TYPE_DIR)
        ? VFS_NODE_DIR
        : VFS_NODE_FILE;
    out_stat->size = info.size;
    return true;
}

int ustar_vfs_readdir(
    void* fs_ctx,
    const char* rel_path,
    VfsDirEntry* entries,
    int max_entries
)
{
    const UstarArchive* archive = (const UstarArchive*)fs_ctx;
    if (archive == 0 || !archive->valid || rel_path == 0 ||
        max_entries < 0 || (max_entries > 0 && entries == 0))
    {
        return -1;
    }

    UstarDirEntry ustar_entries[VFS_MAX_DIR_ENTRIES];
    int limit = max_entries;
    if (limit > VFS_MAX_DIR_ENTRIES)
    {
        limit = VFS_MAX_DIR_ENTRIES;
    }

    int count = ustar_list_dir(archive, rel_path, ustar_entries, limit);
    if (count < 0)
    {
        return -1;
    }

    for (int i = 0; i < count; i++)
    {
        unsigned int j = 0;
        while (j + 1 < VFS_MAX_NAME && ustar_entries[i].name[j] != '\0')
        {
            entries[i].name[j] = ustar_entries[i].name[j];
            j++;
        }
        entries[i].name[j] = '\0';
        entries[i].type = (ustar_entries[i].type == USTAR_TYPE_DIR)
            ? VFS_NODE_DIR
            : VFS_NODE_FILE;
        entries[i].size = ustar_entries[i].size;
    }

    return count;
}

unsigned int ustar_vfs_entry_count(void* fs_ctx)
{
    const UstarArchive* archive = (const UstarArchive*)fs_ctx;
    return (archive != 0 && archive->valid) ? archive->entry_count : 0;
}

unsigned int ustar_vfs_total_bytes(void* fs_ctx)
{
    const UstarArchive* archive = (const UstarArchive*)fs_ctx;
    return (archive != 0 && archive->valid) ? archive->size : 0;
}

const VfsFilesystemOps ustar_vfs_ops = {
    "ustar",
    ustar_vfs_open,
    ustar_vfs_read,
    ustar_vfs_close,
    ustar_vfs_stat,
    ustar_vfs_readdir,
    ustar_vfs_entry_count,
    ustar_vfs_total_bytes,
    0,
    0,
    0
};

} // namespace

const VfsFilesystemOps* ustar_get_vfs_ops()
{
    return &ustar_vfs_ops;
}

bool initrd_validate_bounds(unsigned int phys_addr, unsigned int size)
{
    if (phys_addr < INITRD_PHYS_ADDR || phys_addr >= MEMORY_START)
    {
        return false;
    }
    if (size == 0 || size > INITRD_MAX_SIZE)
    {
        return false;
    }
    if (size > MEMORY_START - phys_addr)
    {
        return false;
    }
    return true;
}

bool init_initrd_vfs()
{
    vfs_init();

    unsigned int info_addr = INITRD_INFO_ADDR;
    asm volatile("" : "+r"(info_addr));
    const volatile InitrdBootInfo* raw =
        (const volatile InitrdBootInfo*)info_addr;

    initrd_state.status = INITRD_STATUS_NONE;
    initrd_state.boot_info.magic = raw->magic;
    initrd_state.boot_info.version = raw->version;
    initrd_state.boot_info.phys_addr = raw->phys_addr;
    initrd_state.boot_info.size = raw->size;
    initrd_state.boot_info.max_size = raw->max_size;
    initrd_state.boot_info.flags = raw->flags;
    initrd_state.archive.base = 0;
    initrd_state.archive.size = 0;
    initrd_state.archive.entry_count = 0;
    initrd_state.archive.valid = false;

    if (initrd_state.boot_info.magic != INITRD_INFO_MAGIC ||
        initrd_state.boot_info.version != INITRD_INFO_VERSION)
    {
        initrd_state.status = INITRD_STATUS_BAD_BOOT_INFO;
        return false;
    }

    if (initrd_state.boot_info.flags & INITRD_FLAG_TOO_LARGE)
    {
        initrd_state.status = INITRD_STATUS_TOO_LARGE;
        return false;
    }

    if (!(initrd_state.boot_info.flags & INITRD_FLAG_PRESENT) ||
        initrd_state.boot_info.size == 0)
    {
        initrd_state.status = INITRD_STATUS_MISSING;
        return false;
    }

    if (!initrd_validate_bounds(
            initrd_state.boot_info.phys_addr,
            initrd_state.boot_info.size
        ))
    {
        initrd_state.status = INITRD_STATUS_INVALID_BOUNDS;
        return false;
    }

    if (!ustar_init(
            &initrd_state.archive,
            (const void*)initrd_state.boot_info.phys_addr,
            initrd_state.boot_info.size
        ))
    {
        initrd_state.status = INITRD_STATUS_BAD_ARCHIVE;
        return false;
    }

    if (!vfs_mount("/", ustar_get_vfs_ops(), &initrd_state.archive))
    {
        initrd_state.status = INITRD_STATUS_MOUNT_FAILED;
        return false;
    }

    initrd_state.status = INITRD_STATUS_MOUNTED;
    return true;
}

const InitrdState* initrd_get_state()
{
    return &initrd_state;
}

const char* initrd_status_string(InitrdStatus status)
{
    switch (status)
    {
        case INITRD_STATUS_MOUNTED:        return "MOUNTED";
        case INITRD_STATUS_MISSING:        return "MISSING";
        case INITRD_STATUS_TOO_LARGE:      return "TOO_LARGE";
        case INITRD_STATUS_BAD_BOOT_INFO:  return "BAD_BOOT_INFO";
        case INITRD_STATUS_INVALID_BOUNDS: return "INVALID_BOUNDS";
        case INITRD_STATUS_BAD_ARCHIVE:    return "BAD_ARCHIVE";
        case INITRD_STATUS_MOUNT_FAILED:   return "MOUNT_FAILED";
        default:                           return "NONE";
    }
}
