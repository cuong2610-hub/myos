#pragma once

#include "drivers/block.h"

#define PARTITION_MAX 8

struct Partition
{
    unsigned long long lba_start;
    unsigned long long sectors;
    unsigned char type;
    bool is_fat;
};

// Reads LBA 0 and parses either GPT (protective MBR 0xEE) or the four MBR
// primary entries. `is_gpt` is set when a protective MBR was found.
unsigned int partition_scan(
    const BlockDevice* device,
    Partition* out,
    unsigned int max,
    bool* is_gpt
);
