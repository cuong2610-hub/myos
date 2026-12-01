#pragma once

#define VFS_MAX_MOUNTS      4
#define VFS_MAX_OPEN_FILES  16
#define VFS_MAX_PATH        256
#define VFS_MAX_NAME        100
#define VFS_MAX_DIR_ENTRIES 24

enum VfsNodeType
{
    VFS_NODE_FILE = 1,
    VFS_NODE_DIR  = 2
};

struct VfsStat
{
    VfsNodeType type;
    unsigned int size;
};

struct VfsDirEntry
{
    char name[VFS_MAX_NAME];
    VfsNodeType type;
    unsigned int size;
};

struct VfsFsInfo
{
    const char* fs_type;
    char mount_point[VFS_MAX_PATH];
    unsigned int total_bytes;
    unsigned int entry_count;
};

struct VfsFile
{
    bool in_use;
    int mount_index;
    unsigned int size;
    unsigned int offset;
    const void* fs_ptr;
    unsigned int fs_private[4];
};

struct VfsFilesystemOps
{
    const char* name;
    bool (*open)(void* fs_ctx, const char* rel_path, VfsFile* file);
    int (*read)(void* fs_ctx, VfsFile* file, void* buffer, unsigned int size);
    void (*close)(void* fs_ctx, VfsFile* file);
    bool (*stat)(void* fs_ctx, const char* rel_path, VfsStat* out_stat);
    int (*readdir)(
        void* fs_ctx,
        const char* rel_path,
        VfsDirEntry* entries,
        int max_entries
    );
    unsigned int (*entry_count)(void* fs_ctx);
    unsigned int (*total_bytes)(void* fs_ctx);
    // Optional write support. Read-only filesystems leave these null.
    bool (*write_file)(
        void* fs_ctx,
        const char* rel_path,
        const void* data,
        unsigned int size
    );
    bool (*unlink)(void* fs_ctx, const char* rel_path);
    bool (*mkdir)(void* fs_ctx, const char* rel_path);
};

// Serializes VFS metadata and filesystem callbacks. Acquire this instead of
// masking interrupts for whole operations: it keeps IRQs enabled while a
// driver polls the disk, so the timer and other IRQs still fire.
void vfs_lock();
void vfs_unlock();

void vfs_init();
bool vfs_normalize_path(const char* input, char* output, unsigned int output_size);
bool vfs_mount(const char* mount_point, const VfsFilesystemOps* ops, void* fs_ctx);
bool vfs_unmount(const char* mount_point);

int vfs_open(const char* path);
int vfs_read(int handle, void* buffer, unsigned int size);
int vfs_close(int handle);
int vfs_seek(int handle, unsigned int offset);
int vfs_readdir(const char* path, VfsDirEntry* entries, int max_entries);
bool vfs_stat(const char* path, VfsStat* out_stat);
bool vfs_write_file(const char* path, const void* data, unsigned int size);
bool vfs_unlink(const char* path);
bool vfs_mkdir(const char* path);

unsigned int vfs_open_count();
unsigned int vfs_mount_count();
bool vfs_get_mount_info(unsigned int index, VfsFsInfo* out_info);
