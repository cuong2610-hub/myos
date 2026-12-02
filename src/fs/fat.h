#pragma once

#include "fs/vfs.h"

enum FatStatus
{
    FAT_STATUS_NONE = 0,
    FAT_STATUS_NO_DEVICE,
    FAT_STATUS_NO_MBR,
    FAT_STATUS_NO_FAT,
    FAT_STATUS_BAD_BPB,
    FAT_STATUS_MOUNTED,
    FAT_STATUS_MOUNT_FAILED
};

struct FatDiskInfo
{
    const struct BlockDevice* device;
    const char* device_name;
    unsigned int part_lba;
    unsigned int part_sectors;
    unsigned int total_sectors;
    unsigned int cluster_bytes;
    unsigned int free_bytes;
    bool is_fat32;
    bool gpt;
};

// Probes ATA drives, finds the first FAT16/FAT32 primary partition, and mounts
// it read/write at /disk.
bool fat_init();

bool fat_is_mounted();
FatStatus fat_get_status();
const char* fat_status_string(FatStatus status);
bool fat_get_disk_info(FatDiskInfo* out_info);

// Validates a 512-byte FAT boot sector against the partition and drive size.
// Used by fat_init() and the self-test; does not touch the mounted volume.
bool fat_validate_bpb(const unsigned char* sector, unsigned int part_lba,
                      unsigned int part_sectors, unsigned int device_sectors);

// Test hook: fail exactly one FAT write after `writes` successful ones.
// 0xFFFFFFFFU disables it.
void fat_test_fail_write_after(unsigned int writes);
const VfsFilesystemOps* fat_get_vfs_ops();
