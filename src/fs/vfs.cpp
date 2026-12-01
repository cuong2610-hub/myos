#include "fs/vfs.h"
#include "arch/cpu.h"
#include "lib/string.h"
#include "sched/task.h"

namespace
{

struct VfsMount
{
    bool active;
    char mount_point[VFS_MAX_PATH];
    unsigned int mount_len;
    const VfsFilesystemOps* ops;
    void* fs_ctx;
};

VfsMount mounts[VFS_MAX_MOUNTS];
VfsFile open_files[VFS_MAX_OPEN_FILES];
volatile bool vfs_locked = false;

unsigned int cstr_len_bounded(const char* s, unsigned int max_len)
{
    unsigned int len = 0;
    while (len < max_len && s[len] != '\0')
    {
        len++;
    }
    return len;
}

void copy_cstr(char* dst, unsigned int dst_size, const char* src)
{
    if (dst == 0 || dst_size == 0)
    {
        return;
    }
    if (src == 0)
    {
        dst[0] = '\0';
        return;
    }
    unsigned int i = 0;
    while (i + 1 < dst_size && src[i] != '\0')
    {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

bool has_trailing_slash(const char* path)
{
    unsigned int len = cstr_len_bounded(path, VFS_MAX_PATH);
    return len > 0 && path[len - 1] == '/';
}

int find_mount_for_path(const char* norm_path, char* rel_path, unsigned int rel_size)
{
    int best_index = -1;
    unsigned int best_len = 0;

    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (!mounts[i].active)
        {
            continue;
        }

        const char* mp = mounts[i].mount_point;
        unsigned int mplen = mounts[i].mount_len;

        if (string_equal(mp, "/"))
        {
            if (best_index < 0 || 1U > best_len)
            {
                best_index = i;
                best_len = 1U;
            }
            continue;
        }

        if (string_starts_with(norm_path, mp) &&
            (norm_path[mplen] == '\0' || norm_path[mplen] == '/'))
        {
            if (best_index < 0 || mplen > best_len)
            {
                best_index = i;
                best_len = mplen;
            }
        }
    }

    if (best_index < 0)
    {
        return -1;
    }

    if (string_equal(mounts[best_index].mount_point, "/"))
    {
        copy_cstr(rel_path, rel_size, norm_path);
    }
    else
    {
        const char* suffix = norm_path + best_len;
        if (suffix[0] == '\0')
        {
            copy_cstr(rel_path, rel_size, "/");
        }
        else
        {
            copy_cstr(rel_path, rel_size, suffix);
        }
    }

    return best_index;
}

void reset_file_slot(int handle)
{
    open_files[handle].in_use = false;
    open_files[handle].mount_index = -1;
    open_files[handle].size = 0;
    open_files[handle].offset = 0;
    open_files[handle].fs_ptr = 0;
    for (int i = 0; i < 4; i++)
    {
        open_files[handle].fs_private[i] = 0;
    }
}

} // namespace

void vfs_lock()
{
    for (;;)
    {
        unsigned int lock_flags = irq_save();
        if (!vfs_locked)
        {
            vfs_locked = true;
            irq_restore(lock_flags);
            return;
        }
        irq_restore(lock_flags);
        // Another task is inside a filesystem callback. Yield instead of
        // spinning with interrupts off, so the timer and IRQs keep running.
        task_yield();
    }
}

void vfs_unlock()
{
    unsigned int lock_flags = irq_save();
    vfs_locked = false;
    irq_restore(lock_flags);
}

void vfs_init()
{
    vfs_lock();
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        mounts[i].active = false;
        mounts[i].mount_point[0] = '\0';
        mounts[i].mount_len = 0;
        mounts[i].ops = 0;
        mounts[i].fs_ctx = 0;
    }
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++)
    {
        reset_file_slot(i);
    }
    vfs_unlock();
}

bool vfs_normalize_path(const char* input, char* output, unsigned int output_size)
{
    if (input == 0 || output == 0 || output_size < 2U || input[0] != '/')
    {
        return false;
    }

    unsigned int out_len = 0;
    unsigned int i = 0;

    while (input[i] != '\0')
    {
        while (input[i] == '/')
        {
            i++;
        }
        if (input[i] == '\0')
        {
            break;
        }

        unsigned int seg_start = i;
        while (input[i] != '\0' && input[i] != '/')
        {
            i++;
        }
        unsigned int seg_len = i - seg_start;

        if (seg_len == 1 && input[seg_start] == '.')
        {
            continue;
        }
        if (seg_len == 2 && input[seg_start] == '.' && input[seg_start + 1] == '.')
        {
            return false;
        }

        if (out_len + 1U + seg_len >= output_size)
        {
            return false;
        }

        output[out_len++] = '/';
        for (unsigned int j = 0; j < seg_len; j++)
        {
            output[out_len++] = input[seg_start + j];
        }
    }

    if (out_len == 0)
    {
        output[0] = '/';
        output[1] = '\0';
    }
    else
    {
        output[out_len] = '\0';
    }

    return true;
}

bool vfs_mount(const char* mount_point, const VfsFilesystemOps* ops, void* fs_ctx)
{
    if (mount_point == 0 || ops == 0 || ops->open == 0 ||
        ops->read == 0 || ops->readdir == 0)
    {
        return false;
    }

    char norm_mp[VFS_MAX_PATH];
    if (!vfs_normalize_path(mount_point, norm_mp, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();

    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (mounts[i].active && string_equal(mounts[i].mount_point, norm_mp))
        {
            vfs_unlock();
            return false;
        }
    }

    int slot = -1;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (!mounts[i].active)
        {
            slot = i;
            break;
        }
    }

    if (slot < 0)
    {
        vfs_unlock();
        return false;
    }

    mounts[slot].active = true;
    copy_cstr(mounts[slot].mount_point, VFS_MAX_PATH, norm_mp);
    mounts[slot].mount_len = cstr_len_bounded(norm_mp, VFS_MAX_PATH);
    mounts[slot].ops = ops;
    mounts[slot].fs_ctx = fs_ctx;

    vfs_unlock();
    return true;
}

bool vfs_unmount(const char* mount_point)
{
    char norm_mp[VFS_MAX_PATH];
    if (!vfs_normalize_path(mount_point, norm_mp, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (mounts[i].active && string_equal(mounts[i].mount_point, norm_mp))
        {
            for (int f = 0; f < VFS_MAX_OPEN_FILES; f++)
            {
                if (open_files[f].in_use && open_files[f].mount_index == i)
                {
                    vfs_unlock();
                    return false;
                }
            }
            mounts[i].active = false;
            mounts[i].mount_point[0] = '\0';
            mounts[i].mount_len = 0;
            mounts[i].ops = 0;
            mounts[i].fs_ctx = 0;
            vfs_unlock();
            return true;
        }
    }
    vfs_unlock();
    return false;
}

int vfs_open(const char* path)
{
    if (path == 0 || has_trailing_slash(path))
    {
        return -1;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return -1;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0)
    {
        vfs_unlock();
        return -1;
    }

    int handle = -1;
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++)
    {
        if (!open_files[i].in_use)
        {
            handle = i;
            break;
        }
    }

    if (handle < 0)
    {
        vfs_unlock();
        return -1;
    }

    reset_file_slot(handle);
    open_files[handle].mount_index = mount_idx;

    if (!mounts[mount_idx].ops->open(
            mounts[mount_idx].fs_ctx,
            rel_path,
            &open_files[handle]
        ))
    {
        reset_file_slot(handle);
        vfs_unlock();
        return -1;
    }

    open_files[handle].in_use = true;
    open_files[handle].offset = 0;

    vfs_unlock();
    return handle;
}

int vfs_read(int handle, void* buffer, unsigned int size)
{
    if (handle < 0 || handle >= VFS_MAX_OPEN_FILES)
    {
        return -1;
    }
    if (size > 0 && buffer == 0)
    {
        return -1;
    }

    vfs_lock();

    if (!open_files[handle].in_use)
    {
        vfs_unlock();
        return -1;
    }

    int mount_idx = open_files[handle].mount_index;
    if (mount_idx < 0 || mount_idx >= VFS_MAX_MOUNTS || !mounts[mount_idx].active)
    {
        vfs_unlock();
        return -1;
    }

    if (size == 0 || open_files[handle].offset >= open_files[handle].size)
    {
        vfs_unlock();
        return 0;
    }

    int bytes_read = mounts[mount_idx].ops->read(
        mounts[mount_idx].fs_ctx,
        &open_files[handle],
        buffer,
        size
    );

    vfs_unlock();
    return bytes_read;
}

int vfs_close(int handle)
{
    if (handle < 0 || handle >= VFS_MAX_OPEN_FILES)
    {
        return -1;
    }

    vfs_lock();

    if (!open_files[handle].in_use)
    {
        vfs_unlock();
        return -1;
    }

    int mount_idx = open_files[handle].mount_index;
    if (mount_idx >= 0 && mount_idx < VFS_MAX_MOUNTS &&
        mounts[mount_idx].active && mounts[mount_idx].ops->close != 0)
    {
        mounts[mount_idx].ops->close(mounts[mount_idx].fs_ctx, &open_files[handle]);
    }

    reset_file_slot(handle);
    vfs_unlock();
    return 0;
}

int vfs_seek(int handle, unsigned int offset)
{
    if (handle < 0 || handle >= VFS_MAX_OPEN_FILES)
    {
        return -1;
    }

    vfs_lock();
    if (!open_files[handle].in_use)
    {
        vfs_unlock();
        return -1;
    }

    if (offset > open_files[handle].size)
    {
        open_files[handle].offset = open_files[handle].size;
    }
    else
    {
        open_files[handle].offset = offset;
    }

    vfs_unlock();
    return (int)open_files[handle].offset;
}

int vfs_readdir(const char* path, VfsDirEntry* entries, int max_entries)
{
    if (path == 0 || max_entries < 0 || (max_entries > 0 && entries == 0))
    {
        return -1;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return -1;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0)
    {
        vfs_unlock();
        return -1;
    }

    int count = mounts[mount_idx].ops->readdir(
        mounts[mount_idx].fs_ctx,
        rel_path,
        entries,
        max_entries
    );

    vfs_unlock();
    return count;
}

bool vfs_stat(const char* path, VfsStat* out_stat)
{
    if (path == 0 || out_stat == 0)
    {
        return false;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0 || mounts[mount_idx].ops->stat == 0)
    {
        vfs_unlock();
        return false;
    }

    bool ok = mounts[mount_idx].ops->stat(
        mounts[mount_idx].fs_ctx,
        rel_path,
        out_stat
    );

    vfs_unlock();
    return ok;
}

bool vfs_write_file(const char* path, const void* data, unsigned int size)
{
    if (path == 0 || (size > 0 && data == 0))
    {
        return false;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0 || mounts[mount_idx].ops->write_file == 0)
    {
        vfs_unlock();
        return false;
    }

    bool ok = mounts[mount_idx].ops->write_file(
        mounts[mount_idx].fs_ctx,
        rel_path,
        data,
        size
    );

    vfs_unlock();
    return ok;
}

bool vfs_unlink(const char* path)
{
    if (path == 0)
    {
        return false;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0 || mounts[mount_idx].ops->unlink == 0)
    {
        vfs_unlock();
        return false;
    }

    bool ok = mounts[mount_idx].ops->unlink(
        mounts[mount_idx].fs_ctx,
        rel_path
    );

    vfs_unlock();
    return ok;
}

bool vfs_mkdir(const char* path)
{
    if (path == 0)
    {
        return false;
    }

    char norm_path[VFS_MAX_PATH];
    if (!vfs_normalize_path(path, norm_path, VFS_MAX_PATH))
    {
        return false;
    }

    vfs_lock();

    char rel_path[VFS_MAX_PATH];
    int mount_idx = find_mount_for_path(norm_path, rel_path, VFS_MAX_PATH);
    if (mount_idx < 0 || mounts[mount_idx].ops->mkdir == 0)
    {
        vfs_unlock();
        return false;
    }

    bool ok = mounts[mount_idx].ops->mkdir(
        mounts[mount_idx].fs_ctx,
        rel_path
    );

    vfs_unlock();
    return ok;
}

unsigned int vfs_open_count()
{
    vfs_lock();
    unsigned int count = 0;
    for (int i = 0; i < VFS_MAX_OPEN_FILES; i++)
    {
        if (open_files[i].in_use)
        {
            count++;
        }
    }
    vfs_unlock();
    return count;
}

unsigned int vfs_mount_count()
{
    vfs_lock();
    unsigned int count = 0;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (mounts[i].active)
        {
            count++;
        }
    }
    vfs_unlock();
    return count;
}

bool vfs_get_mount_info(unsigned int index, VfsFsInfo* out_info)
{
    if (out_info == 0)
    {
        return false;
    }

    vfs_lock();
    unsigned int seen = 0;
    for (int i = 0; i < VFS_MAX_MOUNTS; i++)
    {
        if (!mounts[i].active)
        {
            continue;
        }
        if (seen == index)
        {
            out_info->fs_type = mounts[i].ops->name;
            copy_cstr(out_info->mount_point, VFS_MAX_PATH, mounts[i].mount_point);
            out_info->entry_count = mounts[i].ops->entry_count
                ? mounts[i].ops->entry_count(mounts[i].fs_ctx)
                : 0;
            out_info->total_bytes = mounts[i].ops->total_bytes
                ? mounts[i].ops->total_bytes(mounts[i].fs_ctx)
                : 0;
            vfs_unlock();
            return true;
        }
        seen++;
    }
    vfs_unlock();
    return false;
}
