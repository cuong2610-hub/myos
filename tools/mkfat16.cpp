// Builds a small MBR-partitioned FAT16 disk image for MyOS.
// Usage: mkfat16 <output.img> [size_mib]

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

const unsigned int SECTOR = 512;
const unsigned int PART_START_LBA = 2048;
const unsigned int SECTORS_PER_CLUSTER = 4;
const unsigned int RESERVED_SECTORS = 1;
const unsigned int FAT_COUNT = 2;
const unsigned int ROOT_ENTRIES = 512;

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

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 3)
    {
        std::fprintf(stderr, "usage: %s <output.img> [size_mib]\n", argv[0]);
        return 1;
    }

    unsigned int size_mib = (argc == 3) ? (unsigned int)std::atoi(argv[2]) : 16;
    if (size_mib < 8 || size_mib > 512)
    {
        std::fprintf(stderr, "size_mib must be 8..512\n");
        return 1;
    }

    unsigned int total_sectors = size_mib * 2048;
    if (total_sectors <= PART_START_LBA)
    {
        std::fprintf(stderr, "image too small\n");
        return 1;
    }

    unsigned int part_sectors = total_sectors - PART_START_LBA;
    unsigned int root_dir_sectors =
        (ROOT_ENTRIES * 32 + SECTOR - 1) / SECTOR;

    unsigned int fat_sectors = 1;
    unsigned int clusters = 0;
    for (int pass = 0; pass < 8; pass++)
    {
        unsigned int data_sectors =
            part_sectors - RESERVED_SECTORS - root_dir_sectors -
            FAT_COUNT * fat_sectors;
        clusters = data_sectors / SECTORS_PER_CLUSTER;
        unsigned int needed =
            ((clusters + 2) * 2 + SECTOR - 1) / SECTOR;
        if (needed == fat_sectors)
        {
            break;
        }
        fat_sectors = needed;
    }

    if (clusters < 4085 || clusters >= 65525)
    {
        std::fprintf(
            stderr,
            "cluster count %u is outside FAT16 range (4085..65524)\n",
            clusters
        );
        return 1;
    }

    std::vector<unsigned char> image(total_sectors * SECTOR, 0);

    // MBR partition entry 0: one FAT16 partition.
    unsigned int entry = 446;
    image[entry + 0] = 0x00;
    image[entry + 1] = 0xFE;
    image[entry + 2] = 0xFF;
    image[entry + 3] = 0xFF;
    image[entry + 4] = 0x06;
    image[entry + 5] = 0xFE;
    image[entry + 6] = 0xFF;
    image[entry + 7] = 0xFF;
    put32(image, entry + 8, PART_START_LBA);
    put32(image, entry + 12, part_sectors);
    image[510] = 0x55;
    image[511] = 0xAA;

    unsigned int boot = PART_START_LBA * SECTOR;
    image[boot + 0] = 0xEB;
    image[boot + 1] = 0x3C;
    image[boot + 2] = 0x90;
    put_bytes(image, boot + 3, "MYOSFAT ", 8);
    put16(image, boot + 11, SECTOR);
    image[boot + 13] = (unsigned char)SECTORS_PER_CLUSTER;
    put16(image, boot + 14, RESERVED_SECTORS);
    image[boot + 16] = (unsigned char)FAT_COUNT;
    put16(image, boot + 17, ROOT_ENTRIES);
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
    put16(image, boot + 22, fat_sectors);
    put16(image, boot + 24, 32);
    put16(image, boot + 26, 64);
    put32(image, boot + 28, PART_START_LBA);
    image[boot + 36] = 0x80;
    image[boot + 38] = 0x29;
    put32(image, boot + 39, 0x4D594F53);
    put_bytes(image, boot + 43, "MYOS DISK  ", 11);
    put_bytes(image, boot + 54, "FAT16   ", 8);
    image[boot + 510] = 0x55;
    image[boot + 511] = 0xAA;

    for (unsigned int fat = 0; fat < FAT_COUNT; fat++)
    {
        unsigned int fat_offset =
            boot + (RESERVED_SECTORS + fat * fat_sectors) * SECTOR;
        put16(image, fat_offset + 0, 0xFFF8);
        put16(image, fat_offset + 2, 0xFFFF);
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
        "FAT16 image: %s (%u MiB, partition @ LBA %u, %u clusters of %u B)\n",
        argv[1],
        size_mib,
        PART_START_LBA,
        clusters,
        SECTORS_PER_CLUSTER * SECTOR
    );
    return 0;
}
