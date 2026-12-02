#include "fs/fat.h"
#include "arch/cpu.h"
#include "drivers/block.h"
#include "fs/partition.h"

namespace
{

const unsigned int FAT_SECTOR_SIZE = 512;
const unsigned int FAT16_EOC = 0xFFFF;
const unsigned int FAT32_EOC = 0x0FFFFFFF;
const unsigned int FAT_MAX_COMPONENTS = 8;
const unsigned int FAT_NAME_MAX = 13;

struct FatVolume
{
    bool mounted;
    const BlockDevice* device;
    unsigned long long part_lba;
    unsigned int part_sectors;
    unsigned int total_sectors;
    unsigned int reserved_sectors;
    unsigned int fat_sectors;
    unsigned int fat_count;
    unsigned int root_entries;
    unsigned int root_dir_sectors;
    unsigned int first_data_sector;
    unsigned int cluster_count;
    unsigned int root_cluster;
    bool is_fat32;
    bool gpt;
    unsigned char sectors_per_cluster;
};

struct FatEntry
{
    unsigned char raw[32];
    unsigned int dir_first_cluster;
    bool dir_is_root;
    unsigned int sector_index;
    unsigned int slot;
};

FatVolume fat_vol;
FatStatus fat_status = FAT_STATUS_NONE;

unsigned char fat_sector[FAT_SECTOR_SIZE];
unsigned char fat_dir[FAT_SECTOR_SIZE];
unsigned char fat_data[FAT_SECTOR_SIZE];

unsigned int fat_rd16(const unsigned char* p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

unsigned int fat_rd32(const unsigned char* p)
{
    return (unsigned int)p[0] |
           ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

void fat_wr16(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)(value & 0xFF);
    p[1] = (unsigned char)((value >> 8) & 0xFF);
}

void fat_wr32(unsigned char* p, unsigned int value)
{
    p[0] = (unsigned char)(value & 0xFF);
    p[1] = (unsigned char)((value >> 8) & 0xFF);
    p[2] = (unsigned char)((value >> 16) & 0xFF);
    p[3] = (unsigned char)((value >> 24) & 0xFF);
}

// The first cluster lives in the low word at offset 26; FAT32 uses the
// reserved high word at offset 20 for bits 16..27. FAT16 leaves it zero.
unsigned int fat_entry_cluster(const unsigned char* raw)
{
    return fat_rd16(raw + 26) | ((fat_rd16(raw + 20) & 0x0FFF) << 16);
}

void fat_set_entry_cluster(unsigned char* raw, unsigned int cluster)
{
    fat_wr16(raw + 26, cluster & 0xFFFF);
    fat_wr16(raw + 20, (cluster >> 16) & 0x0FFF);
}

unsigned int fat_cluster_bytes()
{
    return (unsigned int)fat_vol.sectors_per_cluster * FAT_SECTOR_SIZE;
}

unsigned int fat_eoc_value()
{
    return fat_vol.is_fat32 ? FAT32_EOC : FAT16_EOC;
}

bool fat_read_lba(unsigned int lba, void* buffer)
{
    return block_read(fat_vol.device, fat_vol.part_lba + lba, 1, buffer);
}

bool fat_write_lba(unsigned int lba, const void* buffer)
{
    return block_write(fat_vol.device, fat_vol.part_lba + lba, 1, buffer);
}

unsigned int fat_cluster_to_lba(unsigned int cluster)
{
    return fat_vol.first_data_sector +
           (cluster - 2) * fat_vol.sectors_per_cluster;
}

bool fat_cluster_valid(unsigned int cluster)
{
    return cluster >= 2 && cluster < fat_vol.cluster_count + 2;
}

unsigned int fat_fat_get(unsigned int cluster)
{
    if (!fat_cluster_valid(cluster))
    {
        return fat_eoc_value();
    }

    unsigned int entry_size = fat_vol.is_fat32 ? 4 : 2;
    unsigned int offset = cluster * entry_size;
    unsigned int lba = fat_vol.reserved_sectors + offset / FAT_SECTOR_SIZE;

    if (!fat_read_lba(lba, fat_sector))
    {
        return fat_eoc_value();
    }

    unsigned int index = (offset % FAT_SECTOR_SIZE) / entry_size;
    if (fat_vol.is_fat32)
    {
        return fat_rd32(fat_sector + index * 4) & 0x0FFFFFFF;
    }
    return fat_rd16(fat_sector + index * 2);
}

unsigned int fat_fail_write_after = 0xFFFFFFFFU;

bool fat_fat_set(unsigned int cluster, unsigned int value)
{
    if (!fat_cluster_valid(cluster))
    {
        return false;
    }

    if (fat_fail_write_after != 0xFFFFFFFFU)
    {
        if (fat_fail_write_after == 0)
        {
            // One-shot: rollback must be able to write the freed entries.
            fat_fail_write_after = 0xFFFFFFFFU;
            return false;
        }
        fat_fail_write_after--;
    }

    unsigned int entry_size = fat_vol.is_fat32 ? 4 : 2;
    unsigned int offset = cluster * entry_size;
    unsigned int sector_offset = offset / FAT_SECTOR_SIZE;
    unsigned int index = (offset % FAT_SECTOR_SIZE) / entry_size;

    for (unsigned int fat = 0; fat < fat_vol.fat_count; fat++)
    {
        unsigned int lba = fat_vol.reserved_sectors +
                           fat * fat_vol.fat_sectors + sector_offset;

        if (!fat_read_lba(lba, fat_sector))
        {
            return false;
        }

        if (fat_vol.is_fat32)
        {
            unsigned char* slot = fat_sector + index * 4;
            unsigned int old = fat_rd32(slot);
            fat_wr32(slot, (old & 0xF0000000) | (value & 0x0FFFFFFF));
        }
        else
        {
            fat_wr16(fat_sector + index * 2, value);
        }

        if (!fat_write_lba(lba, fat_sector))
        {
            return false;
        }
    }

    return true;
}

unsigned int fat_alloc_cluster()
{
    for (unsigned int cluster = 2;
         cluster < fat_vol.cluster_count + 2;
         cluster++)
    {
        if (fat_fat_get(cluster) == 0)
        {
            if (!fat_fat_set(cluster, fat_eoc_value()))
            {
                return 0;
            }
            return cluster;
        }
    }
    return 0;
}

void fat_free_chain(unsigned int first_cluster)
{
    unsigned int cluster = first_cluster;
    unsigned int guard = 0;

    while (fat_cluster_valid(cluster) && guard++ < fat_vol.cluster_count)
    {
        unsigned int next = fat_fat_get(cluster);
        // Stop on a failed unlink: freeing past it would strand the rest of
        // the chain.
        if (!fat_fat_set(cluster, 0))
        {
            return;
        }
        cluster = next;
    }
}

bool fat_chain_alloc(unsigned int clusters, unsigned int* out_first)
{
    unsigned int first = 0;
    unsigned int previous = 0;

    for (unsigned int i = 0; i < clusters; i++)
    {
        unsigned int cluster = fat_alloc_cluster();
        if (cluster == 0)
        {
            if (first != 0)
            {
                fat_free_chain(first);
            }
            return false;
        }

        if (previous != 0)
        {
            if (!fat_fat_set(previous, cluster))
            {
                // The new cluster was allocated but never linked; free it and
                // the partial chain so no cluster is leaked.
                fat_fat_set(cluster, 0);
                fat_free_chain(first);
                return false;
            }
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
unsigned int fat_chain_seek(unsigned int first_cluster, unsigned int steps)
{
    unsigned int cluster = first_cluster;
    for (unsigned int i = 0; i < steps; i++)
    {
        cluster = fat_fat_get(cluster);
        if (!fat_cluster_valid(cluster))
        {
            return 0;
        }
    }
    return cluster;
}

unsigned int fat_dir_sector_count(unsigned int first_cluster, bool is_root)
{
    if (is_root && !fat_vol.is_fat32)
    {
        return fat_vol.root_dir_sectors;
    }

    unsigned int count = 0;
    unsigned int cluster = (is_root && fat_vol.is_fat32)
        ? fat_vol.root_cluster
        : first_cluster;
    unsigned int guard = 0;

    while (fat_cluster_valid(cluster) && guard++ < fat_vol.cluster_count)
    {
        count += fat_vol.sectors_per_cluster;
        cluster = fat_fat_get(cluster);
    }

    return count;
}

bool fat_dir_sector_lba(
    unsigned int first_cluster,
    bool is_root,
    unsigned int index,
    unsigned int* out_lba
)
{
    if (is_root && !fat_vol.is_fat32)
    {
        if (index >= fat_vol.root_dir_sectors)
        {
            return false;
        }
        *out_lba = fat_vol.first_data_sector -
                   fat_vol.root_dir_sectors + index;
        return true;
    }

    unsigned int start_cluster = (is_root && fat_vol.is_fat32)
        ? fat_vol.root_cluster
        : first_cluster;
    unsigned int cluster = fat_chain_seek(
        start_cluster,
        index / fat_vol.sectors_per_cluster
    );
    if (cluster == 0)
    {
        return false;
    }

    *out_lba = fat_cluster_to_lba(cluster) +
               index % fat_vol.sectors_per_cluster;
    return true;
}

bool fat_to_83(const char* name, unsigned char out[11])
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

void fat_format_name(const unsigned char raw[11], char* out, unsigned int out_size)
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

bool fat_name_equal(const unsigned char raw[11], const unsigned char name[11])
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

bool fat_is_skippable(const unsigned char raw[32])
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

bool fat_scan_dir(
    unsigned int first_cluster,
    bool is_root,
    const unsigned char name[11],
    FatEntry* out
)
{
    unsigned int sectors = fat_dir_sector_count(first_cluster, is_root);

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
        {
            return false;
        }
        if (!fat_read_lba(lba, fat_dir))
        {
            return false;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat_dir + slot * 32;

            if (raw[0] == 0x00)
            {
                return false;
            }
            if (fat_is_skippable(raw))
            {
                continue;
            }
            if (name != 0 && fat_name_equal(raw, name))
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

int fat_split_path(
    const char* rel_path,
    char names[][FAT_NAME_MAX],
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
            if (len + 1 >= FAT_NAME_MAX)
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

bool fat_resolve_dir(
    char names[][FAT_NAME_MAX],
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
        if (!fat_to_83(names[i], name))
        {
            return false;
        }

        FatEntry entry;
        if (!fat_scan_dir(cluster, is_root, name, &entry))
        {
            return false;
        }
        if ((entry.raw[11] & 0x10) == 0)
        {
            return false;
        }

        cluster = fat_entry_cluster(entry.raw);
        is_root = false;

        if (!fat_cluster_valid(cluster))
        {
            return false;
        }
    }

    *out_cluster = cluster;
    *out_is_root = is_root;
    return true;
}

bool fat_lookup(const char* rel_path, FatEntry* out)
{
    char names[FAT_MAX_COMPONENTS][FAT_NAME_MAX];
    int count = fat_split_path(rel_path, names, FAT_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned int cluster = 0;
    bool is_root = true;

    for (int i = 0; i < count; i++)
    {
        unsigned char name[11];
        if (!fat_to_83(names[i], name))
        {
            return false;
        }

        FatEntry entry;
        if (!fat_scan_dir(cluster, is_root, name, &entry))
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

        cluster = fat_entry_cluster(entry.raw);
        is_root = false;

        if (!fat_cluster_valid(cluster))
        {
            return false;
        }
    }

    return false;
}

bool fat_find_free_slot(
    unsigned int first_cluster,
    bool is_root,
    unsigned int* out_sector,
    unsigned int* out_slot
)
{
    unsigned int sectors = fat_dir_sector_count(first_cluster, is_root);
    bool have_deleted = false;
    unsigned int deleted_sector = 0;
    unsigned int deleted_slot = 0;

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
        {
            return false;
        }
        if (!fat_read_lba(lba, fat_dir))
        {
            return false;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            unsigned char first = fat_dir[slot * 32];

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

bool fat_write_dir_entry(
    unsigned int first_cluster,
    bool is_root,
    unsigned int sector_index,
    unsigned int slot,
    const unsigned char raw[32]
)
{
    unsigned int lba = 0;
    if (!fat_dir_sector_lba(first_cluster, is_root, sector_index, &lba))
    {
        return false;
    }
    if (!fat_read_lba(lba, fat_dir))
    {
        return false;
    }

    for (int i = 0; i < 32; i++)
    {
        fat_dir[slot * 32 + i] = raw[i];
    }

    return fat_write_lba(lba, fat_dir);
}

bool fat_write_data(
    unsigned int first_cluster,
    const unsigned char* data,
    unsigned int size
)
{
    unsigned int cluster = first_cluster;
    unsigned int written = 0;

    while (written < size)
    {
        unsigned int base = fat_cluster_to_lba(cluster);

        for (unsigned int sector = 0;
             sector < fat_vol.sectors_per_cluster && written < size;
             sector++)
        {
            for (unsigned int i = 0; i < FAT_SECTOR_SIZE; i++)
            {
                fat_data[i] = (written + i < size)
                    ? data[written + i]
                    : 0;
            }

            if (!fat_write_lba(base + sector, fat_data))
            {
                return false;
            }

            unsigned int chunk = FAT_SECTOR_SIZE;
            if (chunk > size - written)
            {
                chunk = size - written;
            }
            written += chunk;
        }

        if (written < size)
        {
            cluster = fat_fat_get(cluster);
            if (!fat_cluster_valid(cluster))
            {
                return false;
            }
        }
    }

    return true;
}

bool fat_write_file_impl(
    void* fs_ctx,
    const char* rel_path,
    const void* data,
    unsigned int size
)
{
    (void)fs_ctx;

    char names[FAT_MAX_COMPONENTS][FAT_NAME_MAX];
    int count = fat_split_path(rel_path, names, FAT_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned char name[11];
    if (!fat_to_83(names[count - 1], name))
    {
        return false;
    }

    unsigned int parent_cluster = 0;
    bool parent_is_root = true;
    if (!fat_resolve_dir(names, count - 1, &parent_cluster, &parent_is_root))
    {
        return false;
    }

    FatEntry existing;
    bool exists = fat_scan_dir(parent_cluster, parent_is_root, name, &existing);
    if (exists && (existing.raw[11] & 0x10) != 0)
    {
        return false;
    }

    unsigned int cluster_bytes = fat_cluster_bytes();
    unsigned int clusters = (size + cluster_bytes - 1) / cluster_bytes;
    unsigned int first_cluster = 0;

    if (clusters > 0 && !fat_chain_alloc(clusters, &first_cluster))
    {
        return false;
    }

    if (size > 0 && !fat_write_data(first_cluster, (const unsigned char*)data, size))
    {
        fat_free_chain(first_cluster);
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
        old_first = fat_entry_cluster(existing.raw);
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

    fat_set_entry_cluster(raw, first_cluster);
    fat_wr32(raw + 28, size);

    if (exists)
    {
        // Publish the new chain first; only then release the old one. A failed
        // directory write leaves the previous file readable.
        if (!fat_write_dir_entry(
                existing.dir_first_cluster,
                existing.dir_is_root,
                existing.sector_index,
                existing.slot,
                raw
            ))
        {
            fat_free_chain(first_cluster);
            return false;
        }
        fat_free_chain(old_first);
    }
    else
    {
        unsigned int sector_index = 0;
        unsigned int slot = 0;
        if (!fat_find_free_slot(
                parent_cluster,
                parent_is_root,
                &sector_index,
                &slot
            ))
        {
            fat_free_chain(first_cluster);
            return false;
        }
        if (!fat_write_dir_entry(
                parent_cluster,
                parent_is_root,
                sector_index,
                slot,
                raw
            ))
        {
            fat_free_chain(first_cluster);
            return false;
        }
    }

    return true;
}

bool fat_unlink_impl(void* fs_ctx, const char* rel_path)
{
    (void)fs_ctx;

    FatEntry entry;
    if (!fat_lookup(rel_path, &entry))
    {
        return false;
    }

    unsigned int first_cluster = fat_entry_cluster(entry.raw);

    if ((entry.raw[11] & 0x10) != 0)
    {
        unsigned int sectors = fat_dir_sector_count(first_cluster, false);
        for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
        {
            unsigned int lba = 0;
            if (!fat_dir_sector_lba(first_cluster, false, sector_index, &lba) ||
                !fat_read_lba(lba, fat_dir))
            {
                return false;
            }

            for (unsigned int slot = 0; slot < 16; slot++)
            {
                const unsigned char* raw = fat_dir + slot * 32;
                if (raw[0] == 0x00)
                {
                    break;
                }
                if (raw[0] == 0xE5 || fat_is_skippable(raw))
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

    if (!fat_write_dir_entry(
            entry.dir_first_cluster,
            entry.dir_is_root,
            entry.sector_index,
            entry.slot,
            raw
        ))
    {
        return false;
    }

    fat_free_chain(first_cluster);
    return true;
}

bool fat_mkdir_impl(void* fs_ctx, const char* rel_path)
{
    (void)fs_ctx;

    char names[FAT_MAX_COMPONENTS][FAT_NAME_MAX];
    int count = fat_split_path(rel_path, names, FAT_MAX_COMPONENTS);
    if (count <= 0)
    {
        return false;
    }

    unsigned char name[11];
    if (!fat_to_83(names[count - 1], name))
    {
        return false;
    }

    unsigned int parent_cluster = 0;
    bool parent_is_root = true;
    if (!fat_resolve_dir(names, count - 1, &parent_cluster, &parent_is_root))
    {
        return false;
    }

    FatEntry existing;
    if (fat_scan_dir(parent_cluster, parent_is_root, name, &existing))
    {
        return false;
    }

    unsigned int cluster = fat_alloc_cluster();
    if (cluster == 0)
    {
        return false;
    }

    // Zero the new directory cluster so its first sector can hold . and ..
    for (unsigned int sector = 0; sector < FAT_SECTOR_SIZE; sector++)
    {
        fat_dir[sector] = 0;
    }

    for (int i = 0; i < 11; i++)
    {
        fat_dir[i] = ' ';
    }
    fat_dir[0] = '.';
    fat_dir[11] = 0x10;
    fat_set_entry_cluster(fat_dir, cluster);

    for (int i = 0; i < 11; i++)
    {
        fat_dir[32 + i] = ' ';
    }
    fat_dir[32] = '.';
    fat_dir[33] = '.';
    fat_dir[32 + 11] = 0x10;
    fat_set_entry_cluster(
        fat_dir + 32,
        parent_is_root ? (fat_vol.is_fat32 ? fat_vol.root_cluster : 0)
                       : parent_cluster
    );

    bool ok = true;
    for (unsigned int sector = 0;
         sector < fat_vol.sectors_per_cluster && ok;
         sector++)
    {
        if (sector > 0)
        {
            for (unsigned int i = 0; i < FAT_SECTOR_SIZE; i++)
            {
                fat_dir[i] = 0;
            }
        }
        ok = fat_write_lba(fat_cluster_to_lba(cluster) + sector, fat_dir);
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
        fat_set_entry_cluster(raw, cluster);

        unsigned int sector_index = 0;
        unsigned int slot = 0;
        if (!fat_find_free_slot(
                parent_cluster,
                parent_is_root,
                &sector_index,
                &slot
            ))
        {
            ok = false;
        }
        else if (!fat_write_dir_entry(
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
        fat_free_chain(cluster);
        return false;
    }

    return true;
}

bool fat_vfs_open(void* fs_ctx, const char* rel_path, VfsFile* file)
{
    (void)fs_ctx;
    if (rel_path == 0 || file == 0)
    {
        return false;
    }

    FatEntry entry;
    if (!fat_lookup(rel_path, &entry))
    {
        return false;
    }
    if ((entry.raw[11] & 0x10) != 0)
    {
        return false;
    }

    file->size = fat_rd32(entry.raw + 28);
    file->offset = 0;
    file->fs_ptr = 0;
    file->fs_private[0] = fat_entry_cluster(entry.raw);
    return true;
}

int fat_vfs_read(void* fs_ctx, VfsFile* file, void* buffer, unsigned int size)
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

    unsigned int cluster_bytes = fat_cluster_bytes();
    unsigned int cluster = file->fs_private[0];
    unsigned int skip = file->offset;

    while (skip >= cluster_bytes)
    {
        cluster = fat_fat_get(cluster);
        if (!fat_cluster_valid(cluster))
        {
            return -1;
        }
        skip -= cluster_bytes;
    }

    unsigned char* out = (unsigned char*)buffer;
    unsigned int copied = 0;

    while (copied < size)
    {
        unsigned int lba = fat_cluster_to_lba(cluster) +
                           skip / FAT_SECTOR_SIZE;
        unsigned int sector_offset = skip % FAT_SECTOR_SIZE;

        if (!fat_read_lba(lba, fat_data))
        {
            return -1;
        }

        unsigned int chunk = FAT_SECTOR_SIZE - sector_offset;
        if (chunk > size - copied)
        {
            chunk = size - copied;
        }

        for (unsigned int i = 0; i < chunk; i++)
        {
            out[copied + i] = fat_data[sector_offset + i];
        }

        copied += chunk;
        skip += chunk;

        if (skip >= cluster_bytes && copied < size)
        {
            cluster = fat_fat_get(cluster);
            if (!fat_cluster_valid(cluster))
            {
                return -1;
            }
            skip = 0;
        }
    }

    file->offset += copied;
    return (int)copied;
}

void fat_vfs_close(void* fs_ctx, VfsFile* file)
{
    (void)fs_ctx;
    (void)file;
}

bool fat_vfs_stat(void* fs_ctx, const char* rel_path, VfsStat* out_stat)
{
    (void)fs_ctx;
    if (rel_path == 0 || out_stat == 0)
    {
        return false;
    }

    FatEntry entry;
    if (!fat_lookup(rel_path, &entry))
    {
        return false;
    }

    out_stat->type = (entry.raw[11] & 0x10) != 0
        ? VFS_NODE_DIR
        : VFS_NODE_FILE;
    out_stat->size = fat_rd32(entry.raw + 28);
    return true;
}

int fat_vfs_readdir(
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
        char names[FAT_MAX_COMPONENTS][FAT_NAME_MAX];
        int count = fat_split_path(rel_path, names, FAT_MAX_COMPONENTS);
        if (count < 0)
        {
            return -1;
        }
        if (!fat_resolve_dir(names, count, &cluster, &is_root))
        {
            return -1;
        }
    }

    int limit = max_entries;
    if (limit > VFS_MAX_DIR_ENTRIES)
    {
        limit = VFS_MAX_DIR_ENTRIES;
    }

    unsigned int sectors = fat_dir_sector_count(cluster, is_root);
    int found = 0;

    for (unsigned int sector_index = 0; sector_index < sectors; sector_index++)
    {
        unsigned int lba = 0;
        if (!fat_dir_sector_lba(cluster, is_root, sector_index, &lba))
        {
            return -1;
        }
        if (!fat_read_lba(lba, fat_dir))
        {
            return -1;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat_dir + slot * 32;

            if (raw[0] == 0x00)
            {
                return found;
            }
            if (fat_is_skippable(raw))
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

            fat_format_name(raw, entries[found].name, VFS_MAX_NAME);
            entries[found].type = (raw[11] & 0x10) != 0
                ? VFS_NODE_DIR
                : VFS_NODE_FILE;
            entries[found].size = fat_rd32(raw + 28);
            found++;
        }
    }

    return found;
}

unsigned int fat_vfs_entry_count(void* fs_ctx)
{
    (void)fs_ctx;

    unsigned int total = 0;
    unsigned int sectors = fat_dir_sector_count(0, true);
    for (unsigned int sector_index = 0;
         sector_index < sectors;
         sector_index++)
    {
        unsigned int lba = 0;
        if (!fat_dir_sector_lba(0, true, sector_index, &lba) ||
            !fat_read_lba(lba, fat_dir))
        {
            break;
        }

        for (unsigned int slot = 0; slot < 16; slot++)
        {
            const unsigned char* raw = fat_dir + slot * 32;
            if (raw[0] == 0x00)
            {
                return total;
            }
            if (!fat_is_skippable(raw) &&
                !(raw[0] == '.' && (raw[1] == ' ' || raw[1] == '.')))
            {
                total++;
            }
        }
    }

    return total;
}

unsigned int fat_vfs_total_bytes(void* fs_ctx)
{
    (void)fs_ctx;
    return fat_vol.cluster_count * fat_cluster_bytes();
}

unsigned int fat_free_bytes()
{
    unsigned int free_clusters = 0;
    unsigned int clusters_left = fat_vol.cluster_count;
    unsigned int entry_bytes = fat_vol.is_fat32 ? 4 : 2;
    unsigned int entries_per_sector = FAT_SECTOR_SIZE / entry_bytes;

    // One sector read per FAT sector instead of one per entry.
    for (unsigned int sector = 0;
         sector < fat_vol.fat_sectors && clusters_left > 0;
         sector++)
    {
        if (!fat_read_lba(fat_vol.reserved_sectors + sector, fat_sector))
        {
            break;
        }

        for (unsigned int index = 0;
             index < entries_per_sector && clusters_left > 0;
             index++)
        {
            unsigned int cluster = sector * entries_per_sector + index;
            if (cluster < 2)
            {
                continue;
            }
            clusters_left--;

            unsigned int value = fat_vol.is_fat32
                ? (fat_rd32(fat_sector + index * 4) & 0x0FFFFFFF)
                : fat_rd16(fat_sector + index * 2);
            if (value == 0)
            {
                free_clusters++;
            }
        }
    }

    return free_clusters * fat_cluster_bytes();
}

const VfsFilesystemOps fat_vfs_ops = {
    "fat",
    fat_vfs_open,
    fat_vfs_read,
    fat_vfs_close,
    fat_vfs_stat,
    fat_vfs_readdir,
    fat_vfs_entry_count,
    fat_vfs_total_bytes,
    fat_write_file_impl,
    fat_unlink_impl,
    fat_mkdir_impl
};

bool fat_mount_partition(
    const BlockDevice* device,
    unsigned int part_lba,
    unsigned int part_sectors
)
{
    if (device == 0 || device->sectors > 0xFFFFFFFFULL)
    {
        return false;
    }

    if (!block_read(device, part_lba, 1, fat_sector))
    {
        return false;
    }

    if (fat_sector[510] != 0x55 || fat_sector[511] != 0xAA)
    {
        return false;
    }

    if (!fat_validate_bpb(
            fat_sector, part_lba, part_sectors,
            (unsigned int)device->sectors))
    {
        return false;
    }

    unsigned int sectors_per_cluster = fat_sector[13];
    unsigned int reserved = fat_rd16(fat_sector + 14);
    unsigned int fat_count = fat_sector[16];
    unsigned int root_entries = fat_rd16(fat_sector + 17);
    unsigned int total16 = fat_rd16(fat_sector + 19);
    unsigned int fat_size16 = fat_rd16(fat_sector + 22);
    unsigned int total32 = fat_rd32(fat_sector + 32);
    unsigned int fat_size32 = fat_rd32(fat_sector + 36);
    unsigned int root_cluster = fat_rd32(fat_sector + 44);

    // FAT32 leaves the 16-bit root-entry and FAT-size fields zero.
    bool is_fat32 = root_entries == 0 && fat_size16 == 0 && fat_size32 != 0;
    unsigned int fat_size = is_fat32 ? fat_size32 : fat_size16;
    unsigned int total = total16 != 0 ? total16 : total32;
    unsigned int root_dir_sectors = is_fat32
        ? 0
        : (root_entries * 32 + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;
    unsigned int first_data = reserved + fat_count * fat_size + root_dir_sectors;
    unsigned int clusters = (total - first_data) / sectors_per_cluster;

    fat_vol.mounted = true;
    fat_vol.device = device;
    fat_vol.part_lba = part_lba;
    fat_vol.part_sectors = part_sectors;
    fat_vol.total_sectors = total;
    fat_vol.reserved_sectors = reserved;
    fat_vol.fat_sectors = fat_size;
    fat_vol.fat_count = fat_count;
    fat_vol.root_entries = root_entries;
    fat_vol.root_dir_sectors = root_dir_sectors;
    fat_vol.first_data_sector = first_data;
    fat_vol.cluster_count = clusters;
    fat_vol.root_cluster = is_fat32 ? root_cluster : 0;
    fat_vol.is_fat32 = is_fat32;
    fat_vol.sectors_per_cluster = (unsigned char)sectors_per_cluster;
    return true;
}

} // namespace

bool fat_validate_bpb(
    const unsigned char* sector,
    unsigned int part_lba,
    unsigned int part_sectors,
    unsigned int device_sectors
)
{
    if (sector == 0 || part_sectors == 0 ||
        part_lba >= device_sectors ||
        part_sectors > device_sectors - part_lba)
    {
        return false;
    }

    if (sector[510] != 0x55 || sector[511] != 0xAA)
    {
        return false;
    }

    unsigned int bytes_per_sector = fat_rd16(sector + 11);
    unsigned int sectors_per_cluster = sector[13];
    unsigned int reserved = fat_rd16(sector + 14);
    unsigned int fat_count = sector[16];
    unsigned int root_entries = fat_rd16(sector + 17);
    unsigned int total16 = fat_rd16(sector + 19);
    unsigned int fat_size16 = fat_rd16(sector + 22);
    unsigned int total32 = fat_rd32(sector + 32);
    unsigned int fat_size32 = fat_rd32(sector + 36);
    unsigned int root_cluster = fat_rd32(sector + 44);

    // FAT32 leaves the 16-bit root-entry and FAT-size fields zero.
    bool is_fat32 = root_entries == 0 && fat_size16 == 0 && fat_size32 != 0;
    unsigned int fat_size = is_fat32 ? fat_size32 : fat_size16;

    if (bytes_per_sector != FAT_SECTOR_SIZE ||
        sectors_per_cluster == 0 ||
        (sectors_per_cluster & (sectors_per_cluster - 1)) != 0 ||
        sectors_per_cluster > 64 ||
        reserved == 0 || fat_count == 0 || fat_count > 2 ||
        fat_size == 0 ||
        (is_fat32 ? root_cluster < 2 : root_entries == 0) ||
        (is_fat32 && total16 != 0))
    {
        return false;
    }

    unsigned int total = total16 != 0 ? total16 : total32;
    if (total == 0 || total > part_sectors)
    {
        return false;
    }

    unsigned int root_dir_sectors = is_fat32
        ? 0
        : (root_entries * 32 + FAT_SECTOR_SIZE - 1) / FAT_SECTOR_SIZE;

    // Check the layout one addition at a time so a 32-bit FAT size cannot wrap.
    if (fat_size > 0xFFFFFFFFU / fat_count)
    {
        return false;
    }
    unsigned int fat_total = fat_count * fat_size;
    if (reserved > total || fat_total > total - reserved)
    {
        return false;
    }
    unsigned int first_data = reserved + fat_total;
    if (root_dir_sectors > total - first_data)
    {
        return false;
    }
    first_data += root_dir_sectors;
    if (first_data >= total)
    {
        return false;
    }

    unsigned int clusters = (total - first_data) / sectors_per_cluster;

    // FAT16 covers 4085..65524 clusters; FAT32 starts at 65525. FAT12 is
    // rejected here because MyOS does not implement it.
    if (clusters < 4085)
    {
        return false;
    }
    // Cap below the 32-bit edge so `clusters + 2 + entries - 1` cannot wrap.
    if (clusters > 0x0FFFFFF0U)
    {
        return false;
    }
    if (is_fat32 != (clusters >= 65525))
    {
        return false;
    }

    // The FAT must have an entry for every cluster plus the two reserved
    // entries. Divide instead of multiplying a 32-bit sector count by 512.
    unsigned int entries_per_sector = FAT_SECTOR_SIZE / (is_fat32 ? 4 : 2);
    unsigned int needed =
        (clusters + 2 + entries_per_sector - 1) / entries_per_sector;
    if (fat_size < needed)
    {
        return false;
    }

    if (is_fat32 && root_cluster >= clusters + 2)
    {
        return false;
    }

    return true;
}

void fat_test_fail_write_after(unsigned int writes)
{
    fat_fail_write_after = writes;
}

bool fat_init()
{
    fat_vol.mounted = false;
    // A stale countdown from an earlier test would fail a later real write.
    fat_fail_write_after = 0xFFFFFFFFU;
    fat_status = FAT_STATUS_NONE;

    if (block_init() == 0)
    {
        fat_status = FAT_STATUS_NO_DEVICE;
        return false;
    }

    bool saw_partition = false;

    for (unsigned int dev_index = 0; dev_index < block_count(); dev_index++)
    {
        const BlockDevice* device = block_get(dev_index);
        if (device == 0)
        {
            continue;
        }

        Partition parts[PARTITION_MAX];
        bool is_gpt = false;
        unsigned int count =
            partition_scan(device, parts, PARTITION_MAX, &is_gpt);
        if (count == 0)
        {
            continue;
        }
        saw_partition = true;

        for (unsigned int i = 0; i < count; i++)
        {
            if (!parts[i].is_fat)
            {
                continue;
            }

            // The FAT driver still uses 32-bit sector arithmetic.
            if (parts[i].lba_start > 0xFFFFFFFFULL ||
                parts[i].sectors > 0xFFFFFFFFULL)
            {
                continue;
            }

            if (fat_mount_partition(
                    device,
                    (unsigned int)parts[i].lba_start,
                    (unsigned int)parts[i].sectors))
            {
                if (vfs_mount("/disk", fat_get_vfs_ops(), &fat_vol))
                {
                    fat_vol.gpt = is_gpt;
                    fat_status = FAT_STATUS_MOUNTED;
                    return true;
                }
                fat_vol.mounted = false;
                fat_status = FAT_STATUS_MOUNT_FAILED;
                return false;
            }
            fat_status = FAT_STATUS_BAD_BPB;
        }
    }

    fat_status = saw_partition ? FAT_STATUS_NO_FAT : FAT_STATUS_NO_MBR;
    return false;
}

bool fat_is_mounted()
{
    return fat_vol.mounted;
}

FatStatus fat_get_status()
{
    return fat_status;
}

const char* fat_status_string(FatStatus status)
{
    switch (status)
    {
        case FAT_STATUS_MOUNTED:     return "MOUNTED";
        case FAT_STATUS_NO_DEVICE:   return "NO_DEVICE";
        case FAT_STATUS_NO_MBR:      return "NO_MBR";
        case FAT_STATUS_NO_FAT:    return "NO_FAT";
        case FAT_STATUS_BAD_BPB:     return "BAD_BPB";
        case FAT_STATUS_MOUNT_FAILED:return "MOUNT_FAILED";
        default:                       return "NONE";
    }
}

bool fat_get_disk_info(FatDiskInfo* out_info)
{
    if (out_info == 0 || !fat_vol.mounted)
    {
        return false;
    }

    // The free-space scan reads many sectors; share the VFS lock so it cannot
    // interleave with another task's FAT callback on the static buffers.
    vfs_lock();
    out_info->device = fat_vol.device;
    out_info->device_name = fat_vol.device->name;
    out_info->part_lba = (unsigned int)fat_vol.part_lba;
    out_info->part_sectors = fat_vol.part_sectors;
    out_info->total_sectors = fat_vol.total_sectors;
    out_info->cluster_bytes = fat_cluster_bytes();
    out_info->free_bytes = fat_free_bytes();
    out_info->is_fat32 = fat_vol.is_fat32;
    out_info->gpt = fat_vol.gpt;
    vfs_unlock();
    return true;
}

const VfsFilesystemOps* fat_get_vfs_ops()
{
    return &fat_vfs_ops;
}
