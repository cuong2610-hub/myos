#pragma once

#include "fs/partition.h"

// Parses the primary GPT header at LBA 1 and its entry array. Returns the
// number of non-empty partitions, or 0 if the header or entries are invalid.
unsigned int gpt_parse(
    const BlockDevice* device,
    Partition* out,
    unsigned int max
);
