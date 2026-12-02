#include "fs/partition.h"
#include "fs/gpt.h"
#include "fs/mbr.h"

unsigned int partition_scan(
    const BlockDevice* device,
    Partition* out,
    unsigned int max,
    bool* is_gpt
)
{
    if (is_gpt != 0)
    {
        *is_gpt = false;
    }
    if (device == 0 || out == 0 || max == 0)
    {
        return 0;
    }

    unsigned char sector[512];
    if (!block_read(device, 0, 1, sector))
    {
        return 0;
    }
    if (sector[510] != 0x55 || sector[511] != 0xAA)
    {
        return 0;
    }

    bool protective = false;
    for (int i = 0; i < MBR_MAX_PARTITIONS; i++)
    {
        const unsigned char* raw = sector + 446 + i * 16;
        if (raw[4] == 0xEE &&
            (raw[12] | raw[13] | raw[14] | raw[15]) != 0)
        {
            protective = true;
            break;
        }
    }

    if (protective)
    {
        if (is_gpt != 0)
        {
            *is_gpt = true;
        }
        return gpt_parse(device, out, max);
    }

    MbrPartition parts[MBR_MAX_PARTITIONS];
    int found = mbr_parse(sector, parts);
    unsigned int count = 0;

    for (int i = 0; i < MBR_MAX_PARTITIONS && count < max; i++)
    {
        if (parts[i].type == 0 || parts[i].sectors == 0)
        {
            continue;
        }

        out[count].lba_start = parts[i].lba_start;
        out[count].sectors = parts[i].sectors;
        out[count].type = parts[i].type;
        out[count].is_fat = mbr_is_fat_type(parts[i].type);
        count++;
    }

    (void)found;
    return count;
}
