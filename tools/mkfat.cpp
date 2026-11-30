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
            "usage: %s <output.img> [size_mib] [fat16|fat32]\n",
            argv[0]
        );
        return 1;
    }

    const char* kind = (argc == 4) ? argv[3] : "fat32";
    bool fat32;
    if (std::strcmp(kind, "fat32") == 0)
    {
        fat32 = true;
    }
    else if (std::strcmp(kind, "fat16") == 0)
    {
        fat32 = false;
    }
    else
    {
        std::fprintf(stderr, "filesystem must be fat16 or fat32\n");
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
    unsigned int part_sectors = total_sectors - PART_START_LBA;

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
