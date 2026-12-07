#pragma once

#define BLOCK_MAX_DEVICES 8

// A 512-byte-sector block device. Backends reject transfers past `sectors`.
struct BlockDevice
{
    char name[8];
    unsigned long long sectors;
    unsigned int max_request;
    bool (*read)(
        void* ctx,
        unsigned long long lba,
        unsigned int count,
        void* buffer
    );
    bool (*write)(
        void* ctx,
        unsigned long long lba,
        unsigned int count,
        const void* buffer
    );
    // Shared generation pointer lets sibling devices report channel resets.
    const volatile unsigned int* reset_gen;
    void* ctx;
};

// Probes ATA and AHCI. Safe to call more than once.
unsigned int block_init();

bool block_register(const BlockDevice* device);
unsigned int block_count();
const BlockDevice* block_get(unsigned int index);

// Bounds-checked transfer, split into backend-sized requests.
bool block_read(
    const BlockDevice* device,
    unsigned long long lba,
    unsigned int count,
    void* buffer
);
bool block_write(
    const BlockDevice* device,
    unsigned long long lba,
    unsigned int count,
    const void* buffer
);
