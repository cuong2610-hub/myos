# Storage Hardening for MyOS (v2.9.6)

## Goal

Close the five correctness gaps left by v2.9.5 (FAT32) before moving on to GPT
and AHCI:

1. ATA transfers must not keep interrupts disabled for the whole transfer.
2. FAT mount must validate the BPB, the FAT capacity, and partition bounds.
3. FAT allocation/rollback needs a fault-injection test.
4. CI must exercise both FAT16 and FAT32 images.
5. `free_page()` must not release E820-reserved pages; two stale tracked files
   are removed.

Out of scope: GPT, AHCI, x86_64/UEFI, LFN, FSInfo, write-back caching.

## 1. ATA channel lock

`ata_transfer()` currently wraps the whole command (up to 255 sectors plus a
4,000,000-iteration poll) in `irq_save()/irq_restore()`. The timer and every
other IRQ are blocked for the duration.

Design:
- Add one lock per ATA channel (2 channels: drives 0/1 and 2/3).
- `ata_lock(bus)`: test-and-set a `volatile bool` inside a short `irq_save`
  window, restore flags immediately. If busy, `task_yield()` and retry, the
  same pattern as `vfs_lock()`.
- `ata_unlock(bus)`: clear the flag inside a short `irq_save` window.
- `ata_transfer()` takes the channel lock after bounds validation and releases
  it on every return path. The `irq_save/irq_restore` pair around the transfer
  is removed.
- `ata_identify()` stays unlocked: it runs once from `ata_init()` during
  single-threaded boot, and `ata_ready` prevents a second probe.
- A tiny test hook records whether `EFLAGS.IF` was set while the transfer ran,
  so `test_fat` can assert the old behaviour is gone.

Lock order is `vfs_lock -> ata_lock` only; no path takes them in reverse.

## 2. BPB / FAT capacity / partition bounds

`fat_mount_partition()` additions, all before `fat_vol` is populated:

- Partition bounds: reject `part_sectors == 0`, `part_lba >= size_sectors`, or
  `part_sectors > size_sectors - part_lba` using the IDENTIFY size.
- Overflow-safe layout arithmetic: `fat_count * fat_size`, then
  `reserved + fat_total + root_dir_sectors`, checked against `total` one step
  at a time so a 32-bit `fat_size` cannot wrap.
- FAT capacity: the FAT must hold `cluster_count + 2` entries.
  `entries_per_sector = 512 / entry_size`; require
  `fat_size >= (clusters + 2 + entries_per_sector - 1) / entries_per_sector`
  (division, not multiplication, to avoid overflow).
- FAT32 root cluster must satisfy `root_cluster < clusters + 2`.
- FAT type must match the cluster count: `is_fat32 == (clusters >= 65525)`,
  after the existing `clusters >= 4085` floor.
- FAT32 must not set the FAT16 16-bit total; reject `is_fat32 && total16 != 0`.

## 3. FAT fault injection

- `fat.cpp` keeps a countdown `fat_fail_write_after` (default "off").
  `fat_fat_set()` returns `false` once when the countdown reaches zero, then
  disables itself so rollback writes still succeed; otherwise it decrements.
  Reads are unaffected, so the free-space scan still works.
- Public hook in `fat.h`: `void fat_test_fail_write_after(unsigned int writes)`.
- `test_fat` gains two cases:
  - fail on the first FAT write: `vfs_write_file` fails and free space is
    unchanged;
  - fail on the second FAT write (link step): allocation succeeds, the link
    fails, rollback frees both the new cluster and the partial chain, and free
    space is unchanged.
- The hook is reset immediately after each case so a failed assertion cannot
  poison later tests.

## 4. CI FAT16 + FAT32

- `tools/serial-test.sh` takes `DISK_FS` from the environment (default
  `fat32`) and checks `Disk: FAT16` or `Disk: FAT32` against it.
- `Makefile` exports `DISK_FS` to the serial test command.
- `.github/workflows/ci.yml` keeps the existing default build, then adds a
  FAT16 step: `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`. The
  explicit removal is required because the image rule only depends on
  `mkfat`, not on the variables.
- No matrix: one extra step is enough and avoids rebuilding the toolchain job.

## 5. PMM ownership and stale files

No room for a second 128 KiB bitmap: `__bss_end = 0x650c0`, the existing
bitmap ends at `0x86000`, and the linker cap is `0x88000`.

- Record up to 32 E820-reserved ranges in `pmm.cpp` while
  `init_memory_manager()` marks them used (clamped to the bitmap range).
- `free_page()` rejects addresses inside a reserved range before touching the
  bitmap. Double-free stays a no-op through the existing `bitmap_test`.
- `pmm_page_is_reserved()` is the shared predicate and the test hook.
- `test_pmm` finds a reserved E820 range above `MEMORY_START`, asserts the
  predicate reports it, and asserts `free_page()` on it leaves the free count
  unchanged.
- Delete the tracked stray file `tatus --short --untracked-files=all` and the
  unused `boot.nasm` (the Makefile only builds `boot.asm`).

## Version and docs

- Bump `MYOS_VERSION_STRING` and the hardcoded banners/README/initrd readme to
  `v2.9.6`.
- `upgrade_plan.md` gains a v2.9.6 "implemented" block and keeps GPT/AHCI/
  x86_64 in the remaining list.
- README gets a short v2.9.6 note covering the ATA lock, mount validation,
  fault injection, CI matrix, and PMM guard.

## Test strategy

- Red first where practical: the ATA IF hook and the FAT mount/fault cases fail
  against the current code, then pass.
- `make test` must pass for the default 64 MiB FAT32 image and for
  `make DISK_MB=16 DISK_FS=fat16 test`.
- `make` stays warning-free.
- Manual FAT16 regression remains part of the final check.
