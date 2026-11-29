#pragma once

#define MBR_MAX_PARTITIONS 4

struct MbrPartition
{
    bool bootable;
    unsigned char type;
    unsigned int lba_start;
    unsigned int sectors;
};

// Parses the four primary entries of a 512-byte MBR sector.
// Returns the number of non-empty partitions (0 if the sector is not an MBR).
int mbr_parse(const unsigned char* sector, MbrPartition* out);

// Partition types this OS treats as FAT16.
bool mbr_is_fat16_type(unsigned char type);
