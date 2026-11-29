#pragma once

#include "fs/vfs.h"

enum Fat16Status
{
    FAT16_STATUS_NONE = 0,
    FAT16_STATUS_NO_ATA,
    FAT16_STATUS_NO_MBR,
    FAT16_STATUS_NO_FAT16,
    FAT16_STATUS_BAD_BPB,
    FAT16_STATUS_MOUNTED,
    FAT16_STATUS_MOUNT_FAILED
};

struct Fat16DiskInfo
{
    int drive;
    unsigned int part_lba;
    unsigned int part_sectors;
    unsigned int total_sectors;
    unsigned int cluster_bytes;
    unsigned int free_bytes;
};

// Probes ATA drives, finds the first FAT16 primary partition, and mounts it
// read/write at /disk.
bool fat16_init();

bool fat16_is_mounted();
Fat16Status fat16_get_status();
const char* fat16_status_string(Fat16Status status);
bool fat16_get_disk_info(Fat16DiskInfo* out_info);
const VfsFilesystemOps* fat16_get_vfs_ops();
