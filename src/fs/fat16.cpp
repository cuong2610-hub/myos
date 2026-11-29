#include "fs/fat16.h"
#include "arch/cpu.h"
#include "drivers/ata.h"
#include "fs/mbr.h"

namespace
{

const unsigned int FAT16_SECTOR_SIZE = 512;
const unsigned int FAT16_EOC = 0xFFFF;
const unsigned int FAT16_BAD = 0xFFF7;
const unsigned int FAT16_MAX_COMPONENTS = 8;
const unsigned int FAT16_NAME_MAX = 13;

struct Fat16Volume
{
    bool mounted;
    int drive;
    unsigned int part_lba;
    unsigned int part_sectors;
    unsigned int total_sectors;
    unsigned int reserved_sectors;
    unsigned int fat_sectors;
    unsigned int fat_count;
    unsigned int root_entries;
    unsigned int root_dir_sectors;
    unsigned int first_data_sector;
    unsigned int cluster_count;
    unsigned char sectors_per_cluster;
};

struct Fat16Entry
{
    unsigned char raw[32];
    unsigned int dir_first_cluster;
    bool dir_is_root;
    unsigned int sector_index;
    unsigned int slot;
};

Fat16Volume fat16_vol;
Fat16Status fat16_status = FAT16_STATUS_NONE;

unsigned char fat16_sector[FAT16_SECTOR_SIZE];
unsigned char fat16_dir[FAT16_SECTOR_SIZE];
unsigned char fat16_data[FAT16_SECTOR_SIZE];

unsigned int fat16_rd16(const unsigned char* p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

unsigned int fat16_rd32(const unsigned char* p)
{
    return (unsigned int)p[0] |
           ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

void fat16_wr16(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)(value & 0xFF);
    p[1] = (unsigned char)((value >> 8) & 0xFF);
}

void fat16_wr32(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)(value & 0xFF);
    p[1] = (unsigned char)((value >> 8) & 0xFF);
    p[2] = (unsigned char)((value >> 16) & 0xFF);
    p[3] = (unsigned char)((value >> 24) & 0xFF);
}

unsigned int fat16_cluster_bytes()
{
    return (unsigned int)fat16_vol.sectors_per_cluster * FAT16_SECTOR_SIZE;
}

bool fat16_read_lba(unsigned int lba, void* buffer)
{
    return ata_read_sectors(fat16_vol.drive, fat16_vol.part_lba + lba, 1, buffer);
}

bool fat16_write_lba(unsigned int lba, const void* buffer)
{
    return ata_write_sectors(fat16_vol.drive, fat16_vol.part_lba + lba, 1, buffer);
}

unsigned int fat16_cluster_to_lba(unsigned int cluster)
{
    return fat16_vol.first_data_sector +
           (cluster - 2) * fat16_vol.sectors_per_cluster;
}

bool fat16_cluster_valid(unsigned int cluster)
{
    return cluster >= 2 && cluster < FAT16_EOC - 7 &&
           (cluster - 2) < fat16_vol.cluster_count;
}

unsigned int fat16_fat_get(unsigned int cluster)
{
    if (!fat16_cluster_valid(cluster))
    {
        return FAT16_EOC;
    }

    unsigned int offset = cluster * 2;
    unsigned int lba = fat16_vol.reserved_sectors + offset / FAT16_SECTOR_SIZE;

    if (!fat16_read_lba(lba, fat16_sector))
    {
        return FAT16_EOC;
    }

    unsigned int index = (offset % FAT16_SECTOR_SIZE) / 2;
    return fat16_rd16(fat16_sector + index * 2);
}

bool fat16_fat_set(unsigned int cluster, unsigned int value)
{
    if (!fat16_cluster_valid(cluster))
    {
        return false;
    }

    unsigned int offset = cluster * 2;
    unsigned int sector_offset = offset / FAT16_SECTOR_SIZE;
    unsigned int index = (offset % FAT16_SECTOR_SIZE) / 2;

    for (unsigned int fat = 0; fat < fat16_vol.fat_count; fat++)
    {
        unsigned int lba = fat16_vol.reserved_sectors +
                           fat * fat16_vol.fat_sectors + sector_offset;

        if (!fat16_read_lba(lba, fat16_sector))
        {
            return false;
        }

        fat16_wr16(fat16_sector + index * 2, value);

        if (!fat16_write_lba(lba, fat16_sector))
        {
            return false;
        }
    }

    return true;
}

unsigned int fat16_alloc_cluster()
{
    for (unsigned int cluster = 2;
         cluster < fat16_vol.cluster_count + 2;
         cluster++)
    {
        if (fat16_fat_get(cluster) == 0)
        {
            if (!fat16_fat_set(cluster, FAT16_EOC))
            {
                return 0;
            }
            return cluster;
        }
    }
    return 0;
}

void fat16_free_chain(unsigned int first_cluster)
{
    unsigned int cluster = first_cluster;
    unsigned int guard = 0;

    while (fat16_cluster_valid(cluster) && guard++ < fat16_vol.cluster_count)
    {
        unsigned int next = fat16_fat_get(cluster);
        fat16_fat_set(cluster, 0);
        cluster = next;
    }
}

bool fat16_chain_alloc(unsigned int clusters, unsigned int* out_first)
{
    unsigned int first = 0;
    unsigned int previous = 0;

    for (unsigned int i = 0; i < clusters; i++)
    {
        unsigned int cluster = fat16_alloc_cluster();
        if (cluster == 0)
        {
            if (first != 0)
            {
                fat16_free_chain(first);
            }
            return false;
        }

        if (previous != 0)
        {
            fat16_fat_set(previous, cluster);
        }
        else
        {
            first = cluster;
        }
        previous = cluster;
    }

    *out_first = first;
    return true;
}

// Walks `steps` cluster links. Returns 0 on a broken or short chain.
unsigned int fat16_chain_seek(unsigned int first_cluster, unsigned int steps)
{
    unsigned int cluster = first_cluster;
    for (unsigned int i = 0; i < steps; i++)
    {
        cluster = fat16_fat_get(cluster);
        if (!fat16_cluster_valid(cluster))
        {
            return 0;
        }
    }
    return cluster;
}

unsigned int fat16_dir_sector_count(unsigned int first_cluster, bool is_root)
{
    if (is_root)
    {
        return fat16_vol.root_dir_sectors;
    }

    unsigned int count = 0;
    unsigned int cluster = first_cluster;
    unsigned int guard = 0;

    while (fat16_cluster_valid(cluster) && guard++ < fat16_vol.cluster_count)
    {
        count += fat16_vol.sectors_per_cluster;
        cluster = fat16_fat_get(cluster);
    }

    return count;
}

bool fat16_dir_sector_lba(
    unsigned int first_cluster,
    bool is_root,
    unsigned int index,
    unsigned int* out_lba
)
{
    if (is_root)
    {
        if (index >= fat16_vol.root_dir_sectors)
        {
            return false;
        }
        *out_lba = fat16_vol.first_data_sector -
                   fat16_vol.root_dir_sectors + index;
        return true;
    }

    unsigned int cluster = fat16_chain_seek(
        first_cluster,
        index / fat16_vol.sectors_per_cluster
    );
    if (cluster == 0)
    {
        return false;
    }

    *out_lba = fat16_cluster_to_lba(cluster) +
               index % fat16_vol.sectors_per_cluster;
    return true;
}

bool fat16_to_83(const char* name, unsigned char out[11])
{
    if (name == 0 || name[0] == '\0' || name[0] == '.')
    {
        return false;
    }

    for (int i = 0; i < 11; i++)
    {
        out[i] = ' ';
    }

    unsigned int base_len = 0;
    unsigned int ext_len = 0;
    bool in_ext = false;

    for (unsigned int i = 0; name[i] != '\0'; i++)
    {
        char c = name[i];

        if (c == '.')
        {
            if (in_ext)
            {
                return false;
            }
            in_ext = true;
            continue;
        }

        if (c >= 'a' && c <= 'z')
        {
            c = (char)(c - 'a' + 'A');
        }

        bool valid =
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '_' || c == '-' || c == '~' ||
            c == '!' || c == '#' || c == '$' ||
            c == '%' || c == '&' || c == '\'' ||
            c == '(' || c == ')' || c == '@' ||
            c == '^' || c == '`' || c == '{' || c == '}';

        if (!valid)
        {
            return false;
        }

        if (in_ext)
        {
            if (ext_len >= 3)
            {
                return false;
            }
            out[8 + ext_len++] = (unsigned char)c;
        }
        else
        {
            if (base_len >= 8)
            {
                return false;
            }
            out[base_len++] = (unsigned char)c;
        }
    }

    return base_len > 0;
}

void fat16_format_name(const unsigned char raw[11], char* out, unsigned int out_size)
{
    unsigned int pos = 0;

    for (unsigned int i = 0; i < 8 && pos + 1 < out_size; i++)
    {
        if (raw[i] == ' ')
        {
            break;
        }
        out[pos++] = (char)raw[i];
    }

    if (raw[8] != ' ' && pos + 1 < out_size)
    {
        out[pos++] = '.';
        for (unsigned int i = 8; i < 11 && pos + 1 < out_size; i++)
        {
            if (raw[i] == ' ')
            {
                break;
            }
            out[pos++] = (char)raw[i];
        }
    }

    out[pos] = '\0';
}

bool fat16_name_equal(const unsigned char raw[11], const unsigned char name[11])
{
    for (int i = 0; i < 11; i++)
    {
        if (raw[i] != name[i])
        {
            return false;
        }
    }
    return true;
}

bool fat16_is_skippable(const unsigned char raw[32])
{
    unsigned char attr = raw[11];
    if (raw[0] == 0x00 || raw[0] == 0xE5)
    {
        return true;
    }
    if ((attr & 0x0F) == 0x0F || (attr & 0x08) != 0)
    {
        return true;
    }
    return false;
}

bool fat16_scan_dir(
    unsigned int first_cluster,
    bool is_root,
    const unsigned char name[11],
    Fat16Entry* out
)
{
    unsigned int sectors = fat16_dir_sector_count(first_cluster, is_root);

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat16_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
        {
            return false;
        }
        if (!fat16_read_lba(lba, fat16_dir))
        {
            return false;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat16_dir + slot * 32;

            if (raw[0] == 0x00)
            {
                return false;
            }
            if (fat16_is_skippable(raw))
            {
                continue;
            }
            if (name != 0 && fat16_name_equal(raw, name))
            {
                for (int i = 0; i < 32; i++)
                {
                    out->raw[i] = raw[i];
                }
                out->dir_first_cluster = first_cluster;
                out->dir_is_root = is_root;
                out->sector_index = sector_index;
                out->slot = slot;
                return true;
            }
        }
    }

    return false;
}

int fat16_split_path(
    const char* rel_path,
    char names[][FAT16_NAME_MAX],
    int max_names
)
{
    if (rel_path == 0)
    {
        return -1;
    }

    int count = 0;
    unsigned int i = 0;

    while (rel_path[i] != '\0')
    {
        while (rel_path[i] == '/')
        {
            i++;
        }
        if (rel_path[i] == '\0')
        {
            break;
        }
        if (count >= max_names)
        {
            return -1;
        }

        unsigned int len = 0;
        while (rel_path[i] != '\0' && rel_path[i] != '/')
        {
            if (len + 1 >= FAT16_NAME_MAX)
            {
                return -1;
            }
            names[count][len++] = rel_path[i++];
        }
        names[count][len] = '\0';
        count++;
    }

    return count;
}

bool fat16_resolve_dir(
    char names[][FAT16_NAME_MAX],
    int count,
    unsigned int* out_cluster,
    bool* out_is_root
)
{
    unsigned int cluster = 0;
    bool is_root = true;

    for (int i = 0; i < count; i++)
    {
        unsigned char name[11];
        if (!fat16_to_83(names[i], name))
        {
            return false;
        }

        Fat16Entry entry;
        if (!fat16_scan_dir(cluster, is_root, name, &entry))
        {
            return false;
        }
        if ((entry.raw[11] & 0x10) == 0)
        {
            return false;
        }

        cluster = fat16_rd16(entry.raw + 26);
        is_root = false;

        if (!fat16_cluster_valid(cluster))
        {
            return false;
        }
    }

    *out_cluster = cluster;
    *out_is_root = is_root;
    return true;
}

bool fat16_lookup(const char* rel_path, Fat16Entry* out)
{
    char names[FAT16_MAX_COMPONENTS][FAT16_NAME_MAX];
    int count = fat16_split_path(rel_path, names, FAT16_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned int cluster = 0;
    bool is_root = true;

    for (int i = 0; i < count; i++)
    {
        unsigned char name[11];
        if (!fat16_to_83(names[i], name))
        {
            return false;
        }

        Fat16Entry entry;
        if (!fat16_scan_dir(cluster, is_root, name, &entry))
        {
            return false;
        }

        if (i == count - 1)
        {
            *out = entry;
            return true;
        }

        if ((entry.raw[11] & 0x10) == 0)
        {
            return false;
        }

        cluster = fat16_rd16(entry.raw + 26);
        is_root = false;

        if (!fat16_cluster_valid(cluster))
        {
            return false;
        }
    }

    return false;
}

bool fat16_find_free_slot(
    unsigned int first_cluster,
    bool is_root,
    unsigned int* out_sector,
    unsigned int* out_slot
)
{
    unsigned int sectors = fat16_dir_sector_count(first_cluster, is_root);
    bool have_deleted = false;
    unsigned int deleted_sector = 0;
    unsigned int deleted_slot = 0;

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat16_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
        {
            return false;
        }
        if (!fat16_read_lba(lba, fat16_dir))
        {
            return false;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            unsigned char first = fat16_dir[slot * 32];

            if (first == 0x00)
            {
                *out_sector = sector_index;
                *out_slot = slot;
                return true;
            }
            if (first == 0xE5 && !have_deleted)
            {
                have_deleted = true;
                deleted_sector = sector_index;
                deleted_slot = slot;
            }
        }
    }

    if (have_deleted)
    {
        *out_sector = deleted_sector;
        *out_slot = deleted_slot;
        return true;
    }

    return false;
}

bool fat16_write_dir_entry(
    unsigned int first_cluster,
    bool is_root,
    unsigned int sector_index,
    unsigned int slot,
    const unsigned char raw[32]
)
{
    unsigned int lba = 0;
    if (!fat16_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
    {
        return false;
    }
    if (!fat16_read_lba(lba, fat16_dir))
    {
        return false;
    }

    for (int i = 0; i < 32; i++)
    {
        fat16_dir[slot * 32 + i] = raw[i];
    }

    return fat16_write_lba(lba, fat16_dir);
}

bool fat16_write_data(
    unsigned int first_cluster,
    const unsigned char* data,
    unsigned int size
)
{
    unsigned int cluster_bytes = fat16_cluster_bytes();
    unsigned int cluster = first_cluster;
    unsigned int written = 0;

    while (written < size)
    {
        unsigned int base = fat16_cluster_to_lba(cluster);

        for (unsigned int sector = 0;
             sector < fat16_vol.sectors_per_cluster && written < size;
             sector++)
        {
            for (unsigned int i = 0; i < FAT16_SECTOR_SIZE; i++)
            {
                fat16_data[i] = (written + i < size)
                    ? data[written + i]
                    : 0;
            }

            if (!fat16_write_lba(base + sector, fat16_data))
            {
                return false;
            }

            unsigned int chunk = FAT16_SECTOR_SIZE;
            if (chunk > size - written)
            {
                chunk = size - written;
            }
            written += chunk;
        }

        if (written < size)
        {
            cluster = fat16_fat_get(cluster);
            if (!fat16_cluster_valid(cluster))
            {
                return false;
            }
        }
    }

    return true;
}

bool fat16_write_file_impl(
    void* fs_ctx,
    const char* rel_path,
    const void* data,
    unsigned int size
)
{
    (void)fs_ctx;

    char names[FAT16_MAX_COMPONENTS][FAT16_NAME_MAX];
    int count = fat16_split_path(rel_path, names, FAT16_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned char name[11];
    if (!fat16_to_83(names[count - 1], name))
    {
        return false;
    }

    unsigned int parent_cluster = 0;
    bool parent_is_root = true;
    if (!fat16_resolve_dir(names, count - 1, &parent_cluster, &parent_is_root))
    {
        return false;
    }

    Fat16Entry existing;
    bool exists = fat16_scan_dir(parent_cluster, parent_is_root, name, &existing);
    if (exists && (existing.raw[11] & 0x10) != 0)
    {
        return false;
    }

    unsigned int cluster_bytes = fat16_cluster_bytes();
    unsigned int clusters = (size + cluster_bytes - 1) / cluster_bytes;
    unsigned int first_cluster = 0;

    if (clusters > 0 && !fat16_chain_alloc(clusters, &first_cluster))
    {
        return false;
    }

    if (size > 0 && !fat16_write_data(first_cluster, (const unsigned char*)data, size))
    {
        fat16_free_chain(first_cluster);
        return false;
    }

    unsigned char raw[32];
    unsigned int old_first = 0;
    if (exists)
    {
        for (int i = 0; i < 32; i++)
        {
            raw[i] = existing.raw[i];
        }
        old_first = fat16_rd16(existing.raw + 26);
    }
    else
    {
        for (int i = 0; i < 32; i++)
        {
            raw[i] = 0;
        }
        for (int i = 0; i < 11; i++)
        {
            raw[i] = name[i];
        }
        raw[11] = 0x20;
    }

    fat16_wr16(raw + 26, first_cluster);
    fat16_wr32(raw + 28, size);

    if (exists)
    {
        // Publish the new chain first; only then release the old one. A failed
        // directory write leaves the previous file readable.
        if (!fat16_write_dir_entry(
                existing.dir_first_cluster,
                existing.dir_is_root,
                existing.sector_index,
                existing.slot,
                raw
            ))
        {
            fat16_free_chain(first_cluster);
            return false;
        }
        fat16_free_chain(old_first);
    }
    else
    {
        unsigned int sector_index = 0;
        unsigned int slot = 0;
        if (!fat16_find_free_slot(
                parent_cluster,
                parent_is_root,
                &sector_index,
                &slot
            ))
        {
            fat16_free_chain(first_cluster);
            return false;
        }
        if (!fat16_write_dir_entry(
                parent_cluster,
                parent_is_root,
                sector_index,
                slot,
                raw
            ))
        {
            fat16_free_chain(first_cluster);
            return false;
        }
    }

    return true;
}

bool fat16_unlink_impl(void* fs_ctx, const char* rel_path)
{
    (void)fs_ctx;

    Fat16Entry entry;
    if (!fat16_lookup(rel_path, &entry))
    {
        return false;
    }

    unsigned int first_cluster = fat16_rd16(entry.raw + 26);

    if ((entry.raw[11] & 0x10) != 0)
    {
        unsigned int sectors = fat16_dir_sector_count(first_cluster, false);
        for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
        {
            unsigned int lba = 0;
            if (!fat16_dir_sector_lba(first_cluster, false, sector_index, &lba) ||
                !fat16_read_lba(lba, fat16_dir))
            {
                return false;
            }

            for (unsigned int slot = 0; slot < 16; slot++)
            {
                const unsigned char* raw = fat16_dir + slot * 32;
                if (raw[0] == 0x00)
                {
                    break;
                }
                if (raw[0] == 0xE5 || fat16_is_skippable(raw))
                {
                    continue;
                }
                // "." and ".." are the only allowed entries in an empty dir.
                if (raw[0] == '.' && (raw[1] == ' ' || raw[1] == '.'))
                {
                    continue;
                }
                return false;
            }
        }
    }

    unsigned char raw[32];
    for (int i = 0; i < 32; i++)
    {
        raw[i] = entry.raw[i];
    }
    raw[0] = 0xE5;

    if (!fat16_write_dir_entry(
            entry.dir_first_cluster,
            entry.dir_is_root,
            entry.sector_index,
            entry.slot,
            raw
        ))
    {
        return false;
    }

    fat16_free_chain(first_cluster);
    return true;
}

bool fat16_mkdir_impl(void* fs_ctx, const char* rel_path)
{
    (void)fs_ctx;

    char names[FAT16_MAX_COMPONENTS][FAT16_NAME_MAX];
    int count = fat16_split_path(rel_path, names, FAT16_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned char name[11];
    if (!fat16_to_83(names[count - 1], name))
    {
        return false;
    }

    unsigned int parent_cluster = 0;
    bool parent_is_root = true;
    if (!fat16_resolve_dir(names, count - 1, &parent_cluster, &parent_is_root))
    {
        return false;
    }

    Fat16Entry existing;
    if (fat16_scan_dir(parent_cluster, parent_is_root, name, &existing))
    {
        return false;
    }

    unsigned int cluster = fat16_alloc_cluster();
    if (cluster == 0)
    {
        return false;
    }

    // Zero the new directory cluster so its first sector can hold . and ..
    for (unsigned int sector = 0; sector < FAT16_SECTOR_SIZE; sector++)
    {
        fat16_dir[sector] = 0;
    }

    for (int i = 0; i < 11; i++)
    {
        fat16_dir[i] = ' ';
    }
    fat16_dir[0] = '.';
    fat16_dir[11] = 0x10;
    fat16_wr16(fat16_dir + 26, cluster);

    for (int i = 0; i < 11; i++)
    {
        fat16_dir[32 + i] = ' ';
    }
    fat16_dir[32] = '.';
    fat16_dir[33] = '.';
    fat16_dir[32 + 11] = 0x10;
    fat16_wr16(fat16_dir + 32 + 26, parent_is_root ? 0 : parent_cluster);

    bool ok = true;
    for (unsigned int sector = 0;
         sector < fat16_vol.sectors_per_cluster && ok;
         sector++)
    {
        if (sector > 0)
        {
            for (unsigned int i = 0; i < FAT16_SECTOR_SIZE; i++)
            {
                fat16_dir[i] = 0;
            }
        }
        ok = fat16_write_lba(fat16_cluster_to_lba(cluster) + sector, fat16_dir);
    }

    if (ok)
    {
        unsigned char raw[32];
        for (int i = 0; i < 32; i++)
        {
            raw[i] = 0;
        }
        for (int i = 0; i < 11; i++)
        {
            raw[i] = name[i];
        }
        raw[11] = 0x10;
        fat16_wr16(raw + 26, cluster);

        unsigned int sector_index = 0;
        unsigned int slot = 0;
        if (!fat16_find_free_slot(
                parent_cluster,
                parent_is_root,
                &sector_index,
                &slot
            ))
        {
            ok = false;
        }
        else if (!fat16_write_dir_entry(
                     parent_cluster,
                     parent_is_root,
                     sector_index,
                     slot,
                     raw
                 ))
        {
            ok = false;
        }
    }

    if (!ok)
    {
        fat16_free_chain(cluster);
        return false;
    }

    return true;
}

bool fat16_vfs_open(void* fs_ctx, const char* rel_path, VfsFile* file)
{
    (void)fs_ctx;
    if (rel_path == 0 || file == 0)
    {
        return false;
    }

    Fat16Entry entry;
    if (!fat16_lookup(rel_path, &entry))
    {
        return false;
    }
    if ((entry.raw[11] & 0x10) != 0)
    {
        return false;
    }

    file->size = fat16_rd32(entry.raw + 28);
    file->offset = 0;
    file->fs_ptr = 0;
    file->fs_private[0] = fat16_rd16(entry.raw + 26);
    return true;
}

int fat16_vfs_read(void* fs_ctx, VfsFile* file, void* buffer, unsigned int size)
{
    (void)fs_ctx;
    if (file == 0 || buffer == 0 || size == 0)
    {
        return 0;
    }

    if (file->offset >= file->size)
    {
        return 0;
    }

    unsigned int remaining = file->size - file->offset;
    if (size > remaining)
    {
        size = remaining;
    }

    unsigned int cluster_bytes = fat16_cluster_bytes();
    unsigned int cluster = file->fs_private[0];
    unsigned int skip = file->offset;

    while (skip >= cluster_bytes)
    {
        cluster = fat16_fat_get(cluster);
        if (!fat16_cluster_valid(cluster))
        {
            return -1;
        }
        skip -= cluster_bytes;
    }

    unsigned char* out = (unsigned char*)buffer;
    unsigned int copied = 0;

    while (copied < size)
    {
        unsigned int lba = fat16_cluster_to_lba(cluster) +
                           skip / FAT16_SECTOR_SIZE;
        unsigned int sector_offset = skip % FAT16_SECTOR_SIZE;

        if (!fat16_read_lba(lba, fat16_data))
        {
            return -1;
        }

        unsigned int chunk = FAT16_SECTOR_SIZE - sector_offset;
        if (chunk > size - copied)
        {
            chunk = size - copied;
        }

        for (unsigned int i = 0; i < chunk; i++)
        {
            out[copied + i] = fat16_data[sector_offset + i];
        }

        copied += chunk;
        skip += chunk;

        if (skip >= cluster_bytes && copied < size)
        {
            cluster = fat16_fat_get(cluster);
            if (!fat16_cluster_valid(cluster))
            {
                return -1;
            }
            skip = 0;
        }
    }

    file->offset += copied;
    return (int)copied;
}

void fat16_vfs_close(void* fs_ctx, VfsFile* file)
{
    (void)fs_ctx;
    (void)file;
}

bool fat16_vfs_stat(void* fs_ctx, const char* rel_path, VfsStat* out_stat)
{
    (void)fs_ctx;
    if (rel_path == 0 || out_stat == 0)
    {
        return false;
    }

    Fat16Entry entry;
    if (!fat16_lookup(rel_path, &entry))
    {
        return false;
    }

    out_stat->type = (entry.raw[11] & 0x10) != 0
        ? VFS_NODE_DIR
        : VFS_NODE_FILE;
    out_stat->size = fat16_rd32(entry.raw + 28);
    return true;
}

int fat16_vfs_readdir(
    void* fs_ctx,
    const char* rel_path,
    VfsDirEntry* entries,
    int max_entries
)
{
    (void)fs_ctx;
    if (rel_path == 0 || max_entries < 0 ||
        (max_entries > 0 && entries == 0))
    {
        return -1;
    }

    unsigned int cluster = 0;
    bool is_root = true;

    if (!(rel_path[0] == '/' && rel_path[1] == '\0'))
    {
        char names[FAT16_MAX_COMPONENTS][FAT16_NAME_MAX];
        int count = fat16_split_path(rel_path, names, FAT16_MAX_COMPONENTS);
        if (count < 0)
        {
            return -1;
        }
        if (!fat16_resolve_dir(names, count, &cluster, &is_root))
        {
            return -1;
        }
    }

    int limit = max_entries;
    if (limit > VFS_MAX_DIR_ENTRIES)
    {
        limit = VFS_MAX_DIR_ENTRIES;
    }

    unsigned int sectors = fat16_dir_sector_count(cluster, is_root);
    int found = 0;

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat16_dir_sector_lba(cluster, is_root, sector_index, &lba))
        {
            return -1;
        }
        if (!fat16_read_lba(lba, fat16_dir))
        {
            return -1;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat16_dir + slot * 32;

            if (raw[0] == 0x00)
            {
                return found;
            }
            if (fat16_is_skippable(raw))
            {
                continue;
            }
            if (raw[0] == '.' && (raw[1] == ' ' || raw[1] == '.'))
            {
                continue;
            }
            if (found >= limit)
            {
                return found;
            }

            fat16_format_name(raw, entries[found].name, VFS_MAX_NAME);
            entries[found].type = (raw[11] & 0x10) != 0
                ? VFS_NODE_DIR
                : VFS_NODE_FILE;
            entries[found].size = fat16_rd32(raw + 28);
            found++;
        }
    }

    return found;
}

unsigned int fat16_vfs_entry_count(void* fs_ctx)
{
    (void)fs_ctx;

    unsigned int total = 0;
    for (unsigned int sector_index = 0;
         sector_index < fat16_vol.root_dir_sectors;
         sector_index++)
    {
        if (!fat16_read_lba(
                fat16_vol.first_data_sector -
                fat16_vol.root_dir_sectors + sector_index,
                fat16_dir
            ))
        {
            break;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat16_dir + slot * 32;
            if (raw[0] == 0x00)
            {
                return total;
            }
            if (!fat16_is_skippable(raw) &&
                !(raw[0] == '.' && (raw[1] == ' ' || raw[1] == '.')))
            {
                total++;
            }
        }
    }

    return total;
}

unsigned int fat16_vfs_total_bytes(void* fs_ctx)
{
    (void)fs_ctx;
    return fat16_vol.cluster_count * fat16_cluster_bytes();
}

unsigned int fat16_free_bytes()
{
    unsigned int free_clusters = 0;
    unsigned int clusters_left = fat16_vol.cluster_count;

    // One sector read per 256 entries instead of one per entry.
    for (unsigned int sector = 0;
         sector < fat16_vol.fat_sectors && clusters_left > 0;
         sector++)
    {
        if (!fat16_read_lba(fat16_vol.reserved_sectors + sector, fat16_sector))
        {
            break;
        }

        for (unsigned int index = 0;
             index < FAT16_SECTOR_SIZE / 2 && clusters_left > 0;
             index++)
        {
            unsigned int cluster = sector * (FAT16_SECTOR_SIZE / 2) + index;
            if (cluster < 2)
            {
                continue;
            }
            clusters_left--;
            if (fat16_rd16(fat16_sector + index * 2) == 0)
            {
                free_clusters++;
            }
        }
    }

    return free_clusters * fat16_cluster_bytes();
}

const VfsFilesystemOps fat16_vfs_ops = {
    "fat16",
    fat16_vfs_open,
    fat16_vfs_read,
    fat16_vfs_close,
    fat16_vfs_stat,
    fat16_vfs_readdir,
    fat16_vfs_entry_count,
    fat16_vfs_total_bytes,
    fat16_write_file_impl,
    fat16_unlink_impl,
    fat16_mkdir_impl
};

bool fat16_mount_partition(
    int drive,
    unsigned int part_lba,
    unsigned int part_sectors
)
{
    if (!ata_read_sectors(drive, part_lba, 1, fat16_sector))
    {
        return false;
    }

    if (fat16_sector[510] != 0x55 || fat16_sector[511] != 0xAA)
    {
        return false;
    }

    unsigned int bytes_per_sector = fat16_rd16(fat16_sector + 11);
    unsigned int sectors_per_cluster = fat16_sector[13];
    unsigned int reserved = fat16_rd16(fat16_sector + 14);
    unsigned int fat_count = fat16_sector[16];
    unsigned int root_entries = fat16_rd16(fat16_sector + 17);
    unsigned int total16 = fat16_rd16(fat16_sector + 19);
    unsigned int fat_size = fat16_rd16(fat16_sector + 22);
    unsigned int total32 = fat16_rd32(fat16_sector + 32);

    if (bytes_per_sector != FAT16_SECTOR_SIZE ||
        sectors_per_cluster == 0 ||
        (sectors_per_cluster & (sectors_per_cluster - 1)) != 0 ||
        sectors_per_cluster > 64 ||
        reserved == 0 || fat_count == 0 || fat_count > 2 ||
        root_entries == 0 || fat_size == 0)
    {
        return false;
    }

    unsigned int total = total16 != 0 ? total16 : total32;
    if (total == 0 || total > part_sectors)
    {
        return false;
    }

    unsigned int root_dir_sectors =
        (root_entries * 32 + FAT16_SECTOR_SIZE - 1) / FAT16_SECTOR_SIZE;
    unsigned int first_data = reserved + fat_count * fat_size + root_dir_sectors;

    if (first_data >= total)
    {
        return false;
    }

    unsigned int clusters = (total - first_data) / sectors_per_cluster;

    // FAT16 cluster-count range; outside it the volume is FAT12 or FAT32.
    if (clusters < 4085 || clusters >= 65525)
    {
        return false;
    }

    fat16_vol.mounted = true;
    fat16_vol.drive = drive;
    fat16_vol.part_lba = part_lba;
    fat16_vol.part_sectors = part_sectors;
    fat16_vol.total_sectors = total;
    fat16_vol.reserved_sectors = reserved;
    fat16_vol.fat_sectors = fat_size;
    fat16_vol.fat_count = fat_count;
    fat16_vol.root_entries = root_entries;
    fat16_vol.root_dir_sectors = root_dir_sectors;
    fat16_vol.first_data_sector = first_data;
    fat16_vol.cluster_count = clusters;
    fat16_vol.sectors_per_cluster = (unsigned char)sectors_per_cluster;
    return true;
}

} // namespace

bool fat16_init()
{
    fat16_vol.mounted = false;
    fat16_status = FAT16_STATUS_NONE;

    if (!ata_init())
    {
        fat16_status = FAT16_STATUS_NO_ATA;
        return false;
    }

    bool saw_mbr = false;

    for (int drive = 0; drive < ATA_MAX_DRIVES; drive++)
    {
        const AtaDriveInfo* info = ata_get_drive(drive);
        if (info == 0 || !info->present)
        {
            continue;
        }
        if (!ata_read_sectors(drive, 0, 1, fat16_sector))
        {
            continue;
        }

        MbrPartition parts[MBR_MAX_PARTITIONS];
        int count = mbr_parse(fat16_sector, parts);
        if (count == 0)
        {
            continue;
        }
        saw_mbr = true;

        for (int i = 0; i < MBR_MAX_PARTITIONS; i++)
        {
            if (parts[i].type == 0 || parts[i].sectors == 0)
            {
                continue;
            }
            if (!mbr_is_fat16_type(parts[i].type))
            {
                continue;
            }

            if (fat16_mount_partition(drive, parts[i].lba_start, parts[i].sectors))
            {
                if (vfs_mount("/disk", fat16_get_vfs_ops(), &fat16_vol))
                {
                    fat16_status = FAT16_STATUS_MOUNTED;
                    return true;
                }
                fat16_vol.mounted = false;
                fat16_status = FAT16_STATUS_MOUNT_FAILED;
                return false;
            }
            fat16_status = FAT16_STATUS_BAD_BPB;
        }
    }

    fat16_status = saw_mbr ? FAT16_STATUS_NO_FAT16 : FAT16_STATUS_NO_MBR;
    return false;
}

bool fat16_is_mounted()
{
    return fat16_vol.mounted;
}

Fat16Status fat16_get_status()
{
    return fat16_status;
}

const char* fat16_status_string(Fat16Status status)
{
    switch (status)
    {
        case FAT16_STATUS_MOUNTED:     return "MOUNTED";
        case FAT16_STATUS_NO_ATA:      return "NO_ATA";
        case FAT16_STATUS_NO_MBR:      return "NO_MBR";
        case FAT16_STATUS_NO_FAT16:    return "NO_FAT16";
        case FAT16_STATUS_BAD_BPB:     return "BAD_BPB";
        case FAT16_STATUS_MOUNT_FAILED:return "MOUNT_FAILED";
        default:                       return "NONE";
    }
}

bool fat16_get_disk_info(Fat16DiskInfo* out_info)
{
    if (out_info == 0 || !fat16_vol.mounted)
    {
        return false;
    }

    out_info->drive = fat16_vol.drive;
    out_info->part_lba = fat16_vol.part_lba;
    out_info->part_sectors = fat16_vol.part_sectors;
    out_info->total_sectors = fat16_vol.total_sectors;
    out_info->cluster_bytes = fat16_cluster_bytes();
    out_info->free_bytes = fat16_free_bytes();
    return true;
}

const VfsFilesystemOps* fat16_get_vfs_ops()
{
    return &fat16_vfs_ops;
}
