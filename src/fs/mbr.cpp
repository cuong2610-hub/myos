#include "fs/mbr.h"

int mbr_parse(const unsigned char* sector, MbrPartition* out)
{
    if (sector == 0 || out == 0)
    {
        return 0;
    }
    if (sector[510] != 0x55 || sector[511] != 0xAA)
    {
        return 0;
    }

    int count = 0;
    for (int i = 0; i < MBR_MAX_PARTITIONS; i++)
    {
        const unsigned char* raw = sector + 446 + i * 16;

        out[i].bootable = (raw[0] == 0x80);
        out[i].type = raw[4];
        out[i].lba_start =
            (unsigned int)raw[8] |
            ((unsigned int)raw[9] << 8) |
            ((unsigned int)raw[10] << 16) |
            ((unsigned int)raw[11] << 24);
        out[i].sectors =
            (unsigned int)raw[12] |
            ((unsigned int)raw[13] << 8) |
            ((unsigned int)raw[14] << 16) |
            ((unsigned int)raw[15] << 24);

        if (out[i].type != 0 && out[i].sectors != 0)
        {
            count++;
        }
    }

    return count;
}

bool mbr_is_fat_type(unsigned char type)
{
    // 0x01/0x04 are FAT12/FAT16 variants; 0x06 and 0x0E are FAT16;
    // 0x0B and 0x0C are FAT32.
    return type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0E ||
           type == 0x0B || type == 0x0C;
}
