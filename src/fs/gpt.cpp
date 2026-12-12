#include "fs/gpt.h"

namespace
{

const unsigned int GPT_SECTOR_SIZE = 512;
const unsigned int GPT_HEADER_MIN = 92;
const unsigned int GPT_ENTRY_SIZE = 128;
const unsigned int GPT_MAX_ENTRIES = 128;
const unsigned int GPT_REVISION_1_0 = 0x00010000U;

const unsigned char GPT_BASIC_DATA[16] = {
    0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
    0x87, 0xC0, 0x68, 0xB6, 0xB6, 0x26, 0x99, 0xC7
};

const unsigned char GPT_EFI_SYSTEM[16] = {
    0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
    0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B
};

unsigned int gpt_rd32(const unsigned char* p)
{
    return (unsigned int)p[0] |
           ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

unsigned long long gpt_rd64(const unsigned char* p)
{
    return (unsigned long long)gpt_rd32(p) |
           ((unsigned long long)gpt_rd32(p + 4) << 32);
}

unsigned int gpt_crc32(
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

bool guid_is(const unsigned char* entry, const unsigned char* expected)
{
    for (int i = 0; i < 16; i++)
    {
        if (entry[i] != expected[i])
        {
            return false;
        }
    }
    return true;
}

bool entry_is_empty(const unsigned char* entry)
{
    for (int i = 0; i < 16; i++)
    {
        if (entry[i] != 0)
        {
            return false;
        }
    }
    return true;
}

} // namespace

unsigned int gpt_parse(
    const BlockDevice* device,
    Partition* out,
    unsigned int max
)
{
    if (device == 0 || out == 0 || max == 0 || device->sectors < 4)
    {
        return 0;
    }

    unsigned char sector[GPT_SECTOR_SIZE];
    if (!block_read(device, 1, 1, sector))
    {
        return 0;
    }

    if (sector[0] != 'E' || sector[1] != 'F' ||
        sector[2] != 'I' || sector[3] != ' ' ||
        sector[4] != 'P' || sector[5] != 'A' ||
        sector[6] != 'R' || sector[7] != 'T')
    {
        return 0;
    }

    unsigned int revision = gpt_rd32(sector + 8);
    unsigned int header_size = gpt_rd32(sector + 12);
    if (revision != GPT_REVISION_1_0 || gpt_rd32(sector + 20) != 0)
    {
        return 0;
    }
    if (header_size < GPT_HEADER_MIN || header_size > GPT_SECTOR_SIZE)
    {
        return 0;
    }

    unsigned int stored_crc = gpt_rd32(sector + 16);
    sector[16] = 0;
    sector[17] = 0;
    sector[18] = 0;
    sector[19] = 0;
    unsigned int computed_crc =
        gpt_crc32(sector, header_size, 0xFFFFFFFFU) ^ 0xFFFFFFFFU;
    if (computed_crc != stored_crc)
    {
        return 0;
    }

    unsigned long long current_lba = gpt_rd64(sector + 24);
    unsigned long long backup_lba = gpt_rd64(sector + 32);
    unsigned long long first_usable = gpt_rd64(sector + 40);
    unsigned long long last_usable = gpt_rd64(sector + 48);
    if (current_lba != 1 || backup_lba != device->sectors - 1 ||
        backup_lba <= current_lba || first_usable <= current_lba ||
        first_usable > last_usable || last_usable >= backup_lba)
    {
        return 0;
    }

    unsigned int entry_count = gpt_rd32(sector + 80);
    unsigned int entry_size = gpt_rd32(sector + 84);
    unsigned long long entries_lba = gpt_rd64(sector + 72);
    unsigned int stored_entries_crc = gpt_rd32(sector + 88);

    if (entry_count == 0 || entry_count > GPT_MAX_ENTRIES ||
        entry_size != GPT_ENTRY_SIZE)
    {
        return 0;
    }

    unsigned int entries_bytes = entry_count * GPT_ENTRY_SIZE;
    unsigned int entries_sectors = entries_bytes / GPT_SECTOR_SIZE;
    if (entries_bytes % GPT_SECTOR_SIZE != 0)
    {
        entries_sectors++;
    }

    if (entries_lba < 2 || entries_lba > device->sectors ||
        entries_sectors > device->sectors - entries_lba ||
        entries_lba + entries_sectors > first_usable ||
        entries_lba + entries_sectors > backup_lba)
    {
        return 0;
    }

    Partition parsed[GPT_MAX_ENTRIES];
    unsigned int count = 0;
    unsigned int crc = 0xFFFFFFFFU;
    unsigned int remaining = entries_bytes;

    for (unsigned int i = 0; i < entries_sectors; i++)
    {
        if (!block_read(device, entries_lba + i, 1, sector))
        {
            return 0;
        }

        unsigned int take = remaining < GPT_SECTOR_SIZE
            ? remaining
            : GPT_SECTOR_SIZE;
        crc = gpt_crc32(sector, take, crc);

        for (unsigned int offset = 0; offset < take;
             offset += GPT_ENTRY_SIZE)
        {
            const unsigned char* entry = sector + offset;
            if (entry_is_empty(entry))
            {
                continue;
            }

            unsigned long long first_lba = gpt_rd64(entry + 32);
            unsigned long long last_lba = gpt_rd64(entry + 40);

            if (first_lba < first_usable || first_lba > last_lba ||
                last_lba > last_usable)
            {
                return 0;
            }

            for (unsigned int previous = 0; previous < count; previous++)
            {
                unsigned long long prev_end = parsed[previous].lba_start +
                    parsed[previous].sectors - 1;
                if (first_lba <= prev_end &&
                    parsed[previous].lba_start <= last_lba)
                {
                    return 0;
                }
            }
            parsed[count].lba_start = first_lba;
            parsed[count].sectors = last_lba - first_lba + 1;
            parsed[count].type = 0xEE;
            parsed[count].is_fat =
                guid_is(entry, GPT_BASIC_DATA) ||
                guid_is(entry, GPT_EFI_SYSTEM);
            count++;
        }

        remaining -= take;
    }

    if ((crc ^ 0xFFFFFFFFU) != stored_entries_crc)
    {
        return 0;
    }

    unsigned int copied = count < max ? count : max;
    for (unsigned int i = 0; i < copied; i++)
    {
        out[i] = parsed[i];
    }
    return copied;
}
