#pragma once

#define ATA_MAX_DRIVES 4
#define ATA_MODEL_LEN  41

struct AtaDriveInfo
{
    bool present;
    unsigned int size_sectors;
    char model[ATA_MODEL_LEN];
};

struct AtaStats
{
    unsigned int retries;
    unsigned int resets;
    unsigned int reset_failures;
    unsigned int io_errors;
};

#define ATA_MAX_RETRIES 2

// Probes primary/secondary master+slave. Safe to call more than once.
bool ata_init();

const AtaDriveInfo* ata_get_drive(int index);

// LBA28 PIO transfers. `count` is 1..255 sectors of 512 bytes.
bool ata_read_sectors(int drive, unsigned int lba, unsigned char count, void* buffer);
bool ata_write_sectors(int drive, unsigned int lba, unsigned char count, const void* buffer);

// Test hook: true when the most recent accepted transfer ran with IF set.
bool ata_last_transfer_irqs_enabled();
void ata_get_stats(AtaStats* out);
const volatile unsigned int* ata_get_reset_gen(int drive);
void ata_test_fail_next(unsigned int attempts);
