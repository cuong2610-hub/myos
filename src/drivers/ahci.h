#pragma once

// Probes the first AHCI controller on PCI bus 0 and registers each usable
// port as a block device. Safe to call more than once.
unsigned int ahci_init();
