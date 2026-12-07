#pragma once

#define AHCI_MAX_RETRIES 2

struct AhciStats
{
    unsigned int retries;
    unsigned int resets;
    unsigned int reset_failures;
    unsigned int io_errors;
};

// Probes the first AHCI controller on PCI bus 0 and registers each usable
// port as a block device. Safe to call more than once.
unsigned int ahci_init();
void ahci_get_stats(AhciStats* out);
void ahci_test_fail_next(unsigned int attempts);
