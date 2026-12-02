// Builds a small MBR-partitioned FAT16 or FAT32 disk image for MyOS.
// Usage: mkfat <output.img> [size_mib] [fat16|fat32]

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

const unsigned int SECTOR = 512;
const unsigned int PART_START_LBA = 2048;

void put16(std::vector<unsigned char>& image, unsigned int offset, unsigned int value)
{
    image[offset] = (unsigned char)(value & 0xFF);
    image[offset + 1] = (unsigned char)((value >> 8) & 0xFF);
}

void put32(std::vector<unsigned char>& image, unsigned int offset, unsigned int value)
{
    image[offset] = (unsigned char)(value & 0xFF);
    image[offset + 1] = (unsigned char)((value >> 8) & 0xFF);
    image[offset + 2] = (unsigned char)((value >> 16) & 0xFF);
    image[offset + 3] = (unsigned char)((value >> 24) & 0xFF);
}

void put64(
    std::vector<unsigned char>& image,
    unsigned int offset,
    unsigned long long value
)
{
    put32(image, offset, (unsigned int)(value & 0xFFFFFFFFULL));
    put32(image, offset + 4, (unsigned int)(value >> 32));
}

unsigned int crc32(
    const unsigned char* data,
    unsigned int length,
    unsigned int crc
)
{
    for (unsigned int i = 0; i < length; i++)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
        {
            unsigned int mask = 0U - (crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return crc;
}

void put_bytes(
    std::vector<unsigned char>& image,
    unsigned int offset,
    const char* text,
    unsigned int length
)
{
    for (unsigned int i = 0; i < length; i++)
    {
        image[offset + i] = (unsigned char)text[i];
    }
}

// Chooses a FAT size for which the resulting cluster count matches the entry
// width. Two passes are enough in practice; the guard is for bad inputs.
unsigned int fat_sectors_for(
    unsigned int part_sectors,
    unsigned int reserved,
    unsigned int fat_count,
    unsigned int sectors_per_cluster,
    unsigned int root_dir_sectors,
    unsigned int entry_bytes
)
{
    unsigned int fat_sectors = 1;
    for (int pass = 0; pass < 8; pass++)
    {
        unsigned int data_sectors =
            part_sectors - reserved - root_dir_sectors -
            fat_count * fat_sectors;
        unsigned int clusters = data_sectors / sectors_per_cluster;
        unsigned int needed =
            ((clusters + 2) * entry_bytes + SECTOR - 1) / SECTOR;
        if (needed == fat_sectors)
        {
            break;
        }
        fat_sectors = needed;
    }
    return fat_sectors;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 4)
    {
        std::fprintf(
            stderr,
            "usage: %s <output.img> [size_mib] [fat16|fat32|gpt]\n",
            argv[0]
        );
        return 1;
    }

    const char* kind = (argc == 4) ? argv[3] : "fat32";
    bool fat32;
    bool gpt = false;
    if (std::strcmp(kind, "fat32") == 0)
    {
        fat32 = true;
    }
    else if (std::strcmp(kind, "fat16") == 0)
    {
        fat32 = false;
    }
    else if (std::strcmp(kind, "gpt") == 0)
    {
        fat32 = true;
        gpt = true;
    }
    else
    {
        std::fprintf(stderr, "filesystem must be fat16, fat32 or gpt\n");
        return 1;
    }

    unsigned int default_size = fat32 ? 64 : 16;
    unsigned int size_mib = (argc >= 3)
        ? (unsigned int)std::atoi(argv[2])
        : default_size;
    unsigned int min_size = fat32 ? 34 : 8;
    if (size_mib < min_size || size_mib > 512)
    {
        std::fprintf(
            stderr,
            "size_mib must be %u..512 for %s\n",
            min_size,
            kind
        );
        return 1;
    }

    unsigned int total_sectors = size_mib * 2048;
    // GPT reserves the last 33 sectors for the backup entry array and header.
    unsigned int part_sectors =
        total_sectors - PART_START_LBA - (gpt ? 34 : 0);

    unsigned int reserved_sectors = fat32 ? 32 : 1;
    unsigned int fat_count = 2;
    unsigned int root_entries = fat32 ? 0 : 512;
    unsigned int sectors_per_cluster = fat32 ? 1 : 4;
    unsigned int root_dir_sectors = fat32
        ? 0
        : (root_entries * 32 + SECTOR - 1) / SECTOR;
    unsigned int entry_bytes = fat32 ? 4 : 2;

    unsigned int fat_sectors = fat_sectors_for(
        part_sectors,
        reserved_sectors,
        fat_count,
        sectors_per_cluster,
        root_dir_sectors,
        entry_bytes
    );

    unsigned int first_data =
        reserved_sectors + fat_count * fat_sectors + root_dir_sectors;
    unsigned int clusters =
        (part_sectors - first_data) / sectors_per_cluster;

    if (fat32 && clusters < 65525)
    {
        std::fprintf(
            stderr,
            "cluster count %u is below the FAT32 minimum 65525\n",
            clusters
        );
        return 1;
    }
    if (!fat32 && (clusters < 4085 || clusters >= 65525))
    {
        std::fprintf(
            stderr,
            "cluster count %u is outside the FAT16 range\n",
            clusters
        );
        return 1;
    }

    std::vector<unsigned char> image(total_sectors * SECTOR, 0);

    // MBR partition entry 0.
    unsigned int entry = 446;
    image[entry + 0] = 0x00;
    image[entry + 1] = 0xFE;
    image[entry + 2] = 0xFF;
    image[entry + 3] = 0xFF;
    image[entry + 4] = (unsigned char)(fat32 ? 0x0C : 0x06);
    image[entry + 5] = 0xFE;
    image[entry + 6] = 0xFF;
    image[entry + 7] = 0xFF;
    put32(image, entry + 8, PART_START_LBA);
    put32(image, entry + 12, part_sectors);
    image[510] = 0x55;
    image[511] = 0xAA;

    unsigned int boot = PART_START_LBA * SECTOR;
    image[boot + 0] = 0xEB;
    image[boot + 1] = (unsigned char)(fat32 ? 0x58 : 0x3C);
    image[boot + 2] = 0x90;
    put_bytes(image, boot + 3, "MYOSFAT ", 8);
    put16(image, boot + 11, SECTOR);
    image[boot + 13] = (unsigned char)sectors_per_cluster;
    put16(image, boot + 14, reserved_sectors);
    image[boot + 16] = (unsigned char)fat_count;
    put16(image, boot + 17, root_entries);
    if (part_sectors < 65536)
    {
        put16(image, boot + 19, part_sectors);
    }
    else
    {
        put16(image, boot + 19, 0);
        put32(image, boot + 32, part_sectors);
    }
    image[boot + 21] = 0xF8;
    put16(image, boot + 22, fat32 ? 0 : fat_sectors);
    put16(image, boot + 24, 32);
    put16(image, boot + 26, 64);
    put32(image, boot + 28, PART_START_LBA);

    if (fat32)
    {
        put32(image, boot + 36, fat_sectors);
        put16(image, boot + 40, 0);
        put16(image, boot + 42, 0);
        put32(image, boot + 44, 2);
        put16(image, boot + 48, 1);
        put16(image, boot + 50, 6);
        image[boot + 64] = 0x80;
        image[boot + 66] = 0x29;
        put32(image, boot + 67, 0x4D594F53);
        put_bytes(image, boot + 71, "MYOS DISK  ", 11);
        put_bytes(image, boot + 82, "FAT32   ", 8);
    }
    else
    {
        image[boot + 36] = 0x80;
        image[boot + 38] = 0x29;
        put32(image, boot + 39, 0x4D594F53);
        put_bytes(image, boot + 43, "MYOS DISK  ", 11);
        put_bytes(image, boot + 54, "FAT16   ", 8);
    }
    image[boot + 510] = 0x55;
    image[boot + 511] = 0xAA;

    for (unsigned int fat = 0; fat < fat_count; fat++)
    {
        unsigned int fat_offset =
            boot + (reserved_sectors + fat * fat_sectors) * SECTOR;
        if (fat32)
        {
            put32(image, fat_offset + 0, 0x0FFFFFF8);
            put32(image, fat_offset + 4, 0x0FFFFFFF);
            // Cluster 2 is the root directory and is always allocated.
            put32(image, fat_offset + 8, 0x0FFFFFFF);
        }
        else
        {
            put16(image, fat_offset + 0, 0xFFF8);
            put16(image, fat_offset + 2, 0xFFFF);
        }
    }

    if (fat32)
    {
        unsigned int fsinfo = boot + SECTOR;
        put32(image, fsinfo + 0x000, 0x41615252);
        put32(image, fsinfo + 0x1E4, 0x61417272);
        put32(image, fsinfo + 0x1E8, 0xFFFFFFFF);
        put32(image, fsinfo + 0x1EC, 0xFFFFFFFF);
        put32(image, fsinfo + 0x1FC, 0xAA550000);

        for (unsigned int i = 0; i < SECTOR; i++)
        {
            image[boot + 6 * SECTOR + i] = image[boot + i];
            image[boot + 7 * SECTOR + i] = image[fsinfo + i];
        }
    }

    if (gpt)
    {
        static const unsigned char basic_data_guid[16] = {
            0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
            0x87, 0xC0, 0x68, 0xB6, 0xB6, 0x26, 0x99, 0xC7
        };

        // Protective MBR: one 0xEE entry covering the disk.
        for (unsigned int i = 446; i < 510; i++)
        {
            image[i] = 0;
        }
        unsigned int entry = 446;
        image[entry + 1] = 0xFE;
        image[entry + 2] = 0xFF;
        image[entry + 3] = 0xFF;
        image[entry + 4] = 0xEE;
        image[entry + 5] = 0xFE;
        image[entry + 6] = 0xFF;
        image[entry + 7] = 0xFF;
        put32(image, entry + 8, 1);
        unsigned int protective_sectors = total_sectors - 1;
        if (protective_sectors > 0xFFFFFFFFU)
        {
            protective_sectors = 0xFFFFFFFFU;
        }
        put32(image, entry + 12, protective_sectors);

        unsigned int entries_offset = 2 * SECTOR;
        for (unsigned int i = 0; i < 128 * 128; i++)
        {
            image[entries_offset + i] = 0;
        }
        for (unsigned int i = 0; i < 16; i++)
        {
            image[entries_offset + i] = basic_data_guid[i];
            image[entries_offset + 16 + i] = (unsigned char)(0x10 + i);
        }
        put64(image, entries_offset + 32, PART_START_LBA);
        put64(image, entries_offset + 40, total_sectors - 34);
        put32(image, entries_offset + 48, 0);
        put_bytes(image, entries_offset + 56, "M\0y\0O\0S\0", 8);

        unsigned int entries_crc =
            crc32(&image[entries_offset], 128 * 128, 0xFFFFFFFFU) ^
            0xFFFFFFFFU;

        unsigned int header = 1 * SECTOR;
        for (unsigned int i = 0; i < SECTOR; i++)
        {
            image[header + i] = 0;
        }
        put_bytes(image, header + 0, "EFI PART", 8);
        put32(image, header + 8, 0x00010000);
        put32(image, header + 12, 92);
        put32(image, header + 16, 0);
        put64(image, header + 24, 1);
        put64(image, header + 32, total_sectors - 1);
        put64(image, header + 40, 34);
        put64(image, header + 48, total_sectors - 34);
        for (unsigned int i = 0; i < 16; i++)
        {
            image[header + 56 + i] = (unsigned char)(0x40 + i);
        }
        put64(image, header + 72, 2);
        put32(image, header + 80, 128);
        put32(image, header + 84, 128);
        put32(image, header + 88, entries_crc);
        unsigned int header_crc =
            crc32(&image[header], 92, 0xFFFFFFFFU) ^ 0xFFFFFFFFU;
        put32(image, header + 16, header_crc);

        // Backup entry array and header at the end of the disk.
        unsigned int backup_entries = (total_sectors - 33) * SECTOR;
        for (unsigned int i = 0; i < 128 * 128; i++)
        {
            image[backup_entries + i] = image[entries_offset + i];
        }

        unsigned int backup_header = (total_sectors - 1) * SECTOR;
        for (unsigned int i = 0; i < 92; i++)
        {
            image[backup_header + i] = image[header + i];
        }
        put64(image, backup_header + 24, total_sectors - 1);
        put64(image, backup_header + 32, 1);
        put64(image, backup_header + 72, total_sectors - 33);
        put32(image, backup_header + 16, 0);
        unsigned int backup_crc =
            crc32(&image[backup_header], 92, 0xFFFFFFFFU) ^ 0xFFFFFFFFU;
        put32(image, backup_header + 16, backup_crc);
    }

    std::FILE* file = std::fopen(argv[1], "wb");
    if (file == 0)
    {
        std::fprintf(stderr, "cannot write %s\n", argv[1]);
        return 1;
    }
    std::fwrite(image.data(), 1, image.size(), file);
    std::fclose(file);

    std::printf(
        "%s image: %s (%u MiB, partition @ LBA %u, %u clusters of %u B)\n",
        kind,
        argv[1],
        size_mib,
        PART_START_LBA,
        clusters,
        sectors_per_cluster * SECTOR
    );
    return 0;
}
