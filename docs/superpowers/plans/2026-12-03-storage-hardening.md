# Storage Hardening (v3.0.x) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Harden MyOS `v3.0.0` storage reliability across five sequential phases: ATA/AHCI error recovery, an LRU Write-Through block cache, multi-partition FAT mounting, VFAT Long File Names, and FAT consistency checking (`fat_fsck`).

**Architecture:** Build bottom-up along the existing storage stack (`ata`/`ahci` -> `block` -> `partition` -> `fat` -> `vfs` -> `shell`). Drivers manage bounded timeouts, retries, and hardware resets exposing a monotonic `reset_gen`; the block layer hosts a heap-backed 128-sector LRU Write-Through cache that invalidates via `reset_gen` without reverse callbacks; FAT moves from a global `fat_vol` to per-mount `FatVolume` contexts before adding LFN directory chains and a 3-pass heap-bitmap `fat_fsck`.

**Tech Stack:** Freestanding C++ (`-m32 -march=i386`), NASM, MSYS2 UCRT64 (`g++`, `ld`, `make`), QEMU (`qemu-system-i386`), MSYS bash serial test harness.

**Spec:** `docs/superpowers/specs/2026-12-03-storage-hardening-design.md`

## Source Review Update (2026-12-12)

Verified against the current `main` source. ATA/AHCI bounded polling, retry/reset paths and reset-generation tracking are present; FAT allocation rollback and chain traversal guards are present; GPT primary-header and entry CRC checks are present. This review adds stricter GPT metadata and overlap validation with an in-kernel malformed-image regression test. The planned block cache, multiple FAT mount contexts, VFAT long names, and `fat_fsck` are not implemented. The FAT driver still has one global volume and mounts one partition. QEMU verification for this review: default FAT32/IDE, FAT16/IDE, GPT/IDE, and FAT32/AHCI passed. Task/process lock-owner termination remains an open kernel-lifecycle issue and needs a scheduler-safe deferred termination design before changing it.

Do not mark the plan phases complete from this summary: the plan steps and targeted tests still need to be reconciled individually with the implementation.

---

## Global Constraints

- Keep `MYOS_VERSION_STRING` at `v3.0.0`; no x86_64/UEFI work in this plan.
- Static `.bss` must remain below the `0x88000` PMM bitmap ceiling (`linker.ld:52`); allocate cache and `fsck` structures with `kmalloc()`/`kfree()`.
- Early boot calls `fat_init()` -> `block_init()` while `IF == 0` (`src/kernel/main.cpp:118` before `sti` at `:253`): PIT-tick timeout loops MUST check `(read_eflags() & 0x200) != 0 && scheduler_enabled` and fall back to bounded spin loops when `IF == 0`.
- Strict lock order: `vfs_lock -> block_cache_lock -> driver_lock` (`ata_channel_locked` / `ahci_locked`); never acquire locks in reverse, never call `block_cache_*` from drivers, and never hold interrupts disabled across disk polling, retries, resets, or `fsck`.
- Never use 64-bit `/` or `%` in kernel code (`libgcc` is not linked).
- Follow existing code style: K&R braces on their own line, 4-space indent, `unsigned int`, zero warnings (`-Wall -Wextra`), no STL/exceptions in kernel.
- Keep `FIRST_FREE == LAST_FREE` balanced in `tools/serial-test.sh` (boot-persistent cache allocates during `block_init()`/`fat_init()` before shell starts; temporary test/`fsck` allocations must `kfree()` before returning).
- Build command (Windows MSYS2): `& 'D:\msys64\usr\bin\bash.exe' -lc 'export PATH=/ucrt64/bin:/usr/bin:$PATH; cd /d/msys64/home/cuong/myos; make -j4'`
- Regression suite required at the end of every task:
  - `make test` (64 MiB FAT32 IDE)
  - `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
  - `make test-gpt`
  - `make test-ahci`
  - (`make test-multipart` added in Task 3 and included in Tasks 3–5)
- Commit per task; do not push.

## Review Focus

- **ATA channel reset sibling invalidation (Tasks 1 & 2):** `ata_reset_bus(bus)` resets an IDE channel shared by two drives (`ata0`/`ata1` or `ata2`/`ata3`). Both sibling drives must share the channel's `reset_gen` so `block_cache` invalidates cached sectors on *both* drives without drivers calling back into `block_cache`. Verified in Task 2 `test_block_cache()`.
- **Failed write cache poisoning (Task 2):** If `block_write()` fails after driver retries, any previously cached sectors overlapping `(device, lba .. lba+count-1)` must be invalidated so stale or un-persisted data never stays cached. Verified in Task 2 `test_block_cache()`.
- **Open-handle `umount` & missing `/disk` resilience (Task 3):** `fat_unmount_at("/disk")` must fail if a `VfsFile` is open on `/disk`, and `fat_get_disk_info()` must safely handle `/disk` being unmounted while `/disk1` stays mounted. Verified in Task 3 `test_multipart()`.
- **Corrupt LFN fallback & `~1`/`~2` SFN collision (Task 4):** Malformed or checksum-mismatched LFN slots must be discarded and fall back to the SFN 8.3 name rather than poisoning directory lookup/readdir, and two long names sharing an 8.3 prefix must receive distinct `~1`/`~2` SFN aliases. Verified in Task 4 `test_fat_lfn()`.
- **`fsck -r` open-handle refusal & cycle preservation (Task 5):** `fat_fsck("/disk", true, &rep)` must return `false` when a file handle is open on `/disk`, and when a cluster cycle coexists with an orphan cluster, `repair=true` must not free clusters or mark the volume clean. Verified in Task 5 `test_fat_fsck()`.

---

### Task 1: Storage Error Recovery (Phase 1)

**Files:**
- Modify: `src/drivers/ata.h`, `src/drivers/ata.cpp:31-287,291-353`
- Modify: `src/drivers/ahci.h`, `src/drivers/ahci.cpp:46-59,105-132,260-398,458-603`
- Modify: `src/drivers/block.h`, `src/drivers/block.cpp:1-114`
- Modify: `src/kernel/selftest.cpp:1699-1878,1967-1988`
- Modify: `src/kernel/shell.cpp:382-440`

**Interfaces:**
- Consumes: `timer_ticks` (`drivers/pit.h`), `read_eflags()` (`arch/cpu.h`), `task_yield()` / `scheduler_enabled` (`sched/task.h`).
- Produces:
  - In `src/drivers/block.h`:
    - `unsigned int (*get_reset_gen)(void* ctx);` (optional field in `BlockDevice`, or `0` if none)
    - `struct BlockStats { unsigned int read_retries; unsigned int write_retries; unsigned int resets; unsigned int io_errors; };`
    - `void block_get_stats(BlockStats* out);`
    - `unsigned int block_get_reset_gen(const BlockDevice* device);`
    - `void block_record_retry(bool write);` / `void block_record_reset();` / `void block_record_error();` (or backend-agnostic hooks called by drivers outside lock / inside `block.cpp`)
  - In `src/drivers/ata.h`:
    - `void ata_test_fail_next(unsigned int count);` (causes the next `count` single-attempt `ata_transfer_once()` calls to return `false` after lock acquisition, simulating transient or persistent hardware failure)
    - `unsigned int ata_bus_reset_gen(int bus);`
  - In `src/drivers/ahci.h`:
    - `void ahci_test_fail_next(unsigned int count);` (causes the next `count` single-attempt `ahci_command()` data transfers to fail, simulating transient or persistent SATA failure)
    - `unsigned int ahci_port_reset_gen(unsigned int slot);`

- [ ] **Step 1: Write failing recovery assertions in `selftest.cpp` and declare stubs**

Add `BlockStats`, `block_get_stats`, `ata_test_fail_next`, and `ahci_test_fail_next` declarations in `block.h`, `ata.h`, `ahci.h` (with no-op stubs returning zeroed stats so it compiles). Add `test_storage_recovery()` in `src/kernel/selftest.cpp` (wired under `run_fs` as `[TEST] RECOVERY: PASS/FAIL`):
- Read sector 0 of `disk_info.device` normally to verify baseline works.
- Inject 1 transient failure (`ata_test_fail_next(1)` if device is `ata*`, else `ahci_test_fail_next(1)` if `ahci*`), call `block_read(disk_info.device, 0, 1, probe)` -> assert it **returns `true`**, `probe[510] == 0x55 && probe[511] == 0xAA`, and `stats.read_retries` incremented by 1.
- Inject persistent failure (`4` failures > `MAX_RETRIES=2`) on the active backend, call `block_read(disk_info.device, 0, 1, probe)` -> assert it **returns `false`**, `stats.resets` and `stats.io_errors` incremented, `ata_test_fail_next(0)` / `ahci_test_fail_next(0)` resets injector, and a subsequent `block_read(disk_info.device, 0, 1, probe)` **succeeds** (proving lock was released and hardware/port recovered).

- [ ] **Step 2: Run build and tests to verify the new test fails**

Run: `make -j4 && make test`
Expected: `[TEST] RECOVERY: FAIL` (and `TEST FAIL: missing ...` or `SELFTEST_FAIL`).

- [ ] **Step 3: Implement dual-mode PIT/spin timeout, `SRST` reset, and retry loop in `src/drivers/ata.cpp`**

In `src/drivers/ata.cpp`:
- Define `ATA_IO_TIMEOUT_TICKS = 50U` (500 ms at 100 Hz), `ATA_RESET_TIMEOUT_TICKS = 100U`, `ATA_SPIN_FALLBACK = 4000000U`, `ATA_MAX_RETRIES = 2U`.
- Write a dual-mode wait check used by `ata_wait_idle()` and `ata_wait()`: when `(read_eflags() & 0x200) != 0 && scheduler_enabled`, record `start_tick = timer_ticks`, check `((unsigned int)(timer_ticks - start_tick) >= timeout_ticks)` AND cap consecutive non-ticking spins (e.g. `ATA_SPIN_FALLBACK`) before returning `false`, calling `task_yield()` periodically (e.g. every 1024 spins) while waiting; when `IF == 0`, fall back to `ATA_SPIN_FALLBACK`.
- Implement `ata_reset_bus(int bus)`: write `0x04` (`SRST`) to `ata_buses[bus].ctrl`, call `ata_delay_400ns(ctrl)` twice (~800 ns * several iterations >= 5 us), write `0x00`, call `ata_wait_idle(ctrl)`, increment `ata_reset_gen[bus]`, and record reset via `block_record_reset()`.
- Split `ata_transfer()` into `ata_transfer_once(...)` (called under `ata_lock(bus)`), decrementing `ata_fail_inject_count` if `> 0` and returning `false` cleanly after setting `last_transfer_irqs_enabled`.
- In `ata_transfer()`: loop up to `1 + ATA_MAX_RETRIES` attempts under `ata_lock(bus)`. If an attempt fails and more attempts remain, call `block_record_retry(write)` and `ata_reset_bus(bus)`; if the final attempt fails, call `ata_reset_bus(bus)`, `block_record_error()`, `ata_unlock(bus)`, and return `false`.
- Populate `device.get_reset_gen` in `ata_register_block_devices()` to return `ata_reset_gen[bus]` (so `ata0`/`ata1` share `bus 0` and `ata2`/`ata3` share `bus 1`).

- [ ] **Step 4: Implement dual-mode timeout, port stop/`COMRESET`, and retry loop in `src/drivers/ahci.cpp`**

In `src/drivers/ahci.cpp`:
- Define `AHCI_IO_TIMEOUT_TICKS = 50U`, `AHCI_RESET_TIMEOUT_TICKS = 100U`, `AHCI_MAX_RETRIES = 2U`, `PORT_SCTL = 0x2C`, `CMD_FR = 0x4000`.
- Update `ahci_command()` BSY and CI poll loops to use the same `(read_eflags() & 0x200) != 0 && scheduler_enabled` PIT-tick deadline + spin fallback pattern. Check `ahci_fail_inject_count` at the start of data commands (`has_data && command != 0xEC`, or only read/write commands `0x25`/`0x35`).
- Implement `ahci_port_reset(unsigned int port, unsigned int slot)`: stop port (`CMD_ST=0`, wait `CMD_CR==0`; `CMD_FRE=0`, wait `CMD_FR==0`), perform COMRESET via `PORT_SCTL` (`DET = 1`, brief delay, `DET = 0`, wait `(PORT_SSTS & 0x0F) == 3`), call `ahci_port_start(port, slot)`, increment `ahci_reset_gen[slot]`, and call `block_record_reset()`.
- In `ahci_transfer()`: wrap each sector's read/write (+ `FLUSH CACHE EXT` for writes) in a retry loop up to `1 + AHCI_MAX_RETRIES` attempts under `ahci_lock()`. On failure, call `block_record_retry(write)` and `ahci_port_reset(port, slot)`; after final failure, call `block_record_error()`, `ahci_unlock()`, and return `false`.
- Populate `device.get_reset_gen` in `ahci_init()` to return `ahci_reset_gen[slot]`.

- [ ] **Step 5: Add `BlockStats`, `block_get_reset_gen()`, and `disk` output in `block.h/.cpp` & `shell.cpp`**

- Add `BlockStats` tracking in `src/drivers/block.cpp` (protected by `irq_save`/`irq_restore` increments) and `block_get_stats()` / `block_get_reset_gen()`.
- Print recovery stats (`retries`, `resets`, `errors`) at the bottom of `shell_cmd_disk()` in `src/kernel/shell.cpp`.

- [ ] **Step 6: Verify build, `test_storage_recovery`, and full QEMU suite**

Run:
- `make -j4` (verify 0 warnings)
- `make test`
- `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
- `make test-gpt`
- `make test-ahci`
Expected: `[TEST] RECOVERY: PASS`, `SELFTEST_ALL_PASS`, and all 4 QEMU suites pass (`TEST PASS`). Update `tools/serial-test.sh` to assert `[TEST] RECOVERY: PASS`.

- [ ] **Step 7: Commit Phase 1**

```bash
git add src/drivers/ata.h src/drivers/ata.cpp src/drivers/ahci.h src/drivers/ahci.cpp src/drivers/block.h src/drivers/block.cpp src/kernel/shell.cpp src/kernel/selftest.cpp tools/serial-test.sh
git commit -m "feat(storage): add ATA/AHCI timeout, retry and reset recovery"
```

---

### Task 2: Block & Sector Cache Layer (Phase 2)

**Files:**
- Create: `src/drivers/block_cache.h`, `src/drivers/block_cache.cpp`
- Modify: `src/drivers/block.h`, `src/drivers/block.cpp:1-114`
- Modify: `src/kernel/shell.cpp:382-440`
- Modify: `src/kernel/selftest.cpp:1699-1988`
- Modify: `tools/serial-test.sh`

**Interfaces:**
- Consumes: `kmalloc()` (`mm/heap.h`), `irq_save()`/`irq_restore()` (`arch/cpu.h`), `task_yield()` (`sched/task.h`), `block_get_reset_gen()` (`drivers/block.h`), `ata_test_fail_next()` (`drivers/ata.h`), `ahci_test_fail_next()` (`drivers/ahci.h`).
- Produces:
  - In `src/drivers/block_cache.h`:
    - `#define BLOCK_CACHE_SECTORS 128U`
    - `struct BlockCacheStats { unsigned int hits; unsigned int misses; unsigned int writes; unsigned int invalidations; unsigned int capacity; unsigned int used; };`
    - `bool block_cache_init();` (idempotent; allocates 128x512B sector pool + slot metadata via `kmalloc`)
    - `bool block_cache_read(const BlockDevice* device, unsigned long long lba, unsigned int count, void* buffer);`
    - `bool block_cache_write(const BlockDevice* device, unsigned long long lba, unsigned int count, const void* buffer);`
    - `void block_cache_invalidate(const BlockDevice* device);`
    - `void block_cache_invalidate_range(const BlockDevice* device, unsigned long long lba, unsigned int count);`
    - `void block_cache_get_stats(BlockCacheStats* out);`

- [ ] **Step 1: Write failing cache tests in `selftest.cpp` and add stub headers**

Create `src/drivers/block_cache.h` and minimal stub `src/drivers/block_cache.cpp` (returning `false`/bypassing so initial build compiles). Add `test_block_cache()` to `src/kernel/selftest.cpp` (reported as `[TEST] BLOCK_CACHE: PASS/FAIL` under `run_fs`):
- Verify `BlockCacheStats.capacity == BLOCK_CACHE_SECTORS` (128).
- **Hit/Miss test:** Invalidate `disk_info.device`, read sector 0 twice (`block_read`) -> assert `misses` increases on first read and `hits` increases by 1 on second read without incrementing `misses`.
- **Write-Through test:** Write a known pattern to a scratch sector or unused FAT test file (better: use a high scratch sector? Wait: NEVER corrupt the mounted FAT image! Create a temp file via VFS, or read `part_lba`? Actually, reading sector 0 and writing back identical bytes to a safe sector, OR writing via VFS file and re-reading, OR using a non-mounted device? Safest: read LBA 1 (unused gap before partition at LBA 2048 on MBR; or on GPT wait: LBA 1 is GPT header! Never overwrite LBA 1 on GPT!). Better: create `/disk/CACHETST.BIN` via `vfs_write_file`, read it back via `vfs_open`+`vfs_read` -> assert `hits` increased after write-through populated cache, then `vfs_unlink`).
- **Failed write invalidation test (Review Focus #2):** Ensure sector 0 is cached (`hits` verified), inject persistent write failure (`ata_test_fail_next(4)` or `ahci_test_fail_next(4)`), call `block_write(disk_info.device, 0, 1, probe)` -> assert `block_write` returns `false`, reset fault injector, read sector 0 again -> assert `misses` incremented (proving the failed write invalidated sector 0!).
- **ATA channel sibling-drive reset invalidation test (Review Focus #1):** When a present `ata*` device is tested, cache sector 0 of `disk_info.device`, inject persistent failure on `ata_test_fail_next(4)` during a read of any sector on `disk_info.device` (or sibling drive on the same bus if 2 ATA drives exist, plus always verify `reset_gen` delta on `disk_info.device` triggers `block_cache_invalidate` and increments `invalidations`), then read sector 0 again -> assert `misses` incremented!

- [ ] **Step 2: Run build and test to verify failure**

Run: `make -j4 && make test`
Expected: `[TEST] BLOCK_CACHE: FAIL`.

- [ ] **Step 3: Implement `src/drivers/block_cache.cpp` and integrate with `block.cpp`**

In `src/drivers/block_cache.cpp`:
- Maintain `block_cache_locked` (`irq_save` + `task_yield` lock matching `vfs_lock`).
- Allocate `slots` array (`BLOCK_CACHE_SECTORS` structs: `valid`, `device`, `lba`, `last_used`) and `data_pool` (`128 * 512 = 65536` bytes) once in `block_cache_init()` using `kmalloc()`. Track `device_last_reset_gen[BLOCK_MAX_DEVICES]` (indexed by matching `block_get(i)` pointer).
- Implement `sync_reset_gen_locked(device)`: compare `block_get_reset_gen(device)` against stored `last_gen`; if changed, invalidate cached entries for `device` AND (if another registered `BlockDevice` has a matching `get_reset_gen` function/bus value that also changed, check all `block_get(0..N-1)`!) invalidate every device whose `reset_gen` advanced — automatically handling ATA sibling drives on the same bus without any driver callback!
- Implement `block_cache_read(...)`:
  - If `!cache_ready`, fall back directly to raw chunked `device->read()` + `sync_reset_gen`.
  - Under `block_cache_lock()`: `sync_reset_gen_locked(device)`. For each sector `cur = lba .. lba+count-1`:
    - On cache hit: update `last_used = ++use_clock`, copy 512B to caller buffer, `stats.hits++`.
    - On cache miss: `stats.misses++`. Determine contiguous missing batch `batch` up to `min(remaining_sectors, device->max_request)`; if `count == 1` (typical FAT single-sector read), allow read-ahead up to `min(4U, device->max_request)` bounded by `device->sectors - cur` and stopping before any already-cached sector. Allocate/use a 1-page or stack 512B..2048B bounce buffer (e.g. `4 * 512 = 2048` bytes max per read-ahead batch) or read directly into evicted LRU cache slots (`device->read()` runs under `block_cache_lock -> driver_lock`). On `device->read()` failure, `sync_reset_gen_locked(device)`, do NOT mark slots valid, release lock, return `false`. On success, `sync_reset_gen_locked(device)`, insert read sectors into LRU slots (if `reset_gen` didn't change during this call; if `reset_gen` *did* change, invalidate first before inserting or skip caching), copy requested bytes to caller buffer.
- Implement `block_cache_write(...)`:
  - Under `block_cache_lock()`: `stats.writes++`, call chunked `device->write()` (`block_cache_lock -> driver_lock`).
  - Always run `sync_reset_gen_locked(device)` after `device->write()`.
  - If `device->write()` fails: call `invalidate_range_locked(device, lba, count)`, unlock, return `false`.
  - If `device->write()` succeeds: update matching cached sectors in-place (or insert into LRU slots if room/evictable), unlock, return `true`.
- Update `src/drivers/block.cpp`:
  - `block_init()` calls `ata_init()`, `ahci_init()`, then `block_cache_init()` (note: in `main.cpp`, `init_heap()` ran before `fat_init()`, so `kmalloc` is ready; guard `block_cache_init()` safely if `heap` isn't ready).
  - Route `block_read()` / `block_write()` through `block_cache_read()` / `block_cache_write()` (keeping existing bounds checks `count == 0`, null pointers, `lba >= sectors`, `count > sectors - lba` first).
- Update `shell_cmd_disk()` in `src/kernel/shell.cpp` to print cache stats (`hits`, `misses`, `used/capacity`).

- [ ] **Step 4: Run build, `test_block_cache`, and full QEMU suite**

Run:
- `make -j4` (0 warnings)
- `make test`
- `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
- `make test-gpt`
- `make test-ahci`
Expected: `[TEST] BLOCK_CACHE: PASS`, `FIRST_FREE == LAST_FREE` passes, all 4 QEMU suites pass. Update `tools/serial-test.sh` to assert `[TEST] BLOCK_CACHE: PASS`.

- [ ] **Step 5: Commit Phase 2**

```bash
git add src/drivers/block_cache.h src/drivers/block_cache.cpp src/drivers/block.h src/drivers/block.cpp src/kernel/shell.cpp src/kernel/selftest.cpp tools/serial-test.sh
git commit -m "feat(storage): add 128-sector LRU write-through block cache"
```

---

### Task 3: Multiple Partitions (Phase 3)

**Files:**
- Modify: `src/fs/vfs.h:3-95`, `src/fs/vfs.cpp:239-325,646-708`
- Modify: `src/fs/fat.h:1-46`, `src/fs/fat.cpp:1-1719`
- Modify: `src/kernel/main.cpp:145-167`, `src/kernel/shell.cpp:382-440,809-835,1725-1755`
- Modify: `tools/mkfat.cpp:101-411`, `Makefile:200-223`, `tools/serial-test.sh`
- Modify: `src/kernel/selftest.cpp:1699-1988`

**Interfaces:**
- Consumes: `partition_scan()` (`fs/partition.h`), `block_cache_invalidate()` (`drivers/block_cache.h`), `vfs_mount()`/`vfs_unmount()` (`fs/vfs.h`).
- Produces:
  - In `src/fs/vfs.h`:
    - `#define VFS_MAX_MOUNTS 8`
    - `unsigned int vfs_mount_open_count(const char* mount_point);`
  - In `src/fs/fat.h`:
    - `#define FAT_MAX_VOLUMES 4`
    - `FatDiskInfo` gains `char mount_point[VFS_MAX_PATH];`
    - `unsigned int fat_volume_count();`
    - `bool fat_get_volume_info(unsigned int index, FatDiskInfo* out_info);` (dense active indexing `0..fat_volume_count()-1`)
    - `bool fat_get_disk_info(FatDiskInfo* out_info);` (returns info for `"/disk"`, or volume `0` if `"/disk"` is not mounted)
    - `bool fat_mount_at(const BlockDevice* device, unsigned int part_lba, unsigned int part_sectors, bool is_gpt, const char* mount_point);`
    - `bool fat_unmount_at(const char* mount_point);`

- [ ] **Step 1: Add `multipart` image mode to `tools/mkfat.cpp` and `test-multipart` to `Makefile`**

In `tools/mkfat.cpp`:
- Add a 4th filesystem mode `"multipart"` (default 80 MiB): builds an MBR disk image with **two** primary FAT partitions:
  - Partition 0 (LBA `2048`, size `48 MiB`): FAT32 (`0x0C`).
  - Partition 1 (immediately following Partition 0, size `30 MiB` or `16 MiB`): FAT16 (`0x06`, e.g., `16 MiB` = `32768` sectors, clusters in `4085..65524` range!).
  - Factor out the BPB + FAT table + FSInfo formatting loop into a helper `format_fat_partition(...)` in `tools/mkfat.cpp` so `fat16`, `fat32`, `gpt`, and `multipart` share one path cleanly.
In `Makefile`:
- Add `test-multipart` target building `DISK_FS=multipart` and running `tools/serial-test.sh` with `DISK_FS=multipart`.
In `tools/serial-test.sh`:
- Accept `DISK_FS=multipart` (`DISK_LABEL=FAT32`, `EXPECT_MULTIPART=1`), and when `EXPECT_MULTIPART=1`, assert `/disk1` is mounted and `mkfile /disk1/p2.txt ok2` + `cat /disk1/p2.txt` + `rm /disk1/p2.txt` work alongside `/disk`.

- [ ] **Step 2: Write failing multi-partition test in `selftest.cpp` and declare new `fat.h`/`vfs.h` APIs**

- Update `src/fs/vfs.h` (`VFS_MAX_MOUNTS = 8`, `vfs_mount_open_count`) and `src/fs/fat.h` (`FAT_MAX_VOLUMES = 4`, `mount_point` field in `FatDiskInfo`, new declarations with stub implementations returning `0`/`false`).
- Add `test_multipart()` in `src/kernel/selftest.cpp` (reported as `[TEST] MULTIPART: PASS/FAIL` when `fat_volume_count() >= 2`, or testing `fat_unmount_at`/`fat_mount_at` on single volume as well!):
  - On all systems (`fat_volume_count() >= 1`): open a file on `/disk`, verify `fat_unmount_at("/disk")` **returns `false`** (Review Focus #3: open-handle guard), close handle, verify `fat_unmount_at("/disk")` succeeds, verify `fat_get_disk_info()` handles missing `/disk` cleanly (returns `false` if 0 volumes left, or falls back if another volume exists), then remount `/disk` via `fat_mount_at(...)` and assert `/disk` works again.
  - When `fat_volume_count() >= 2`: verify `fat_get_volume_info(0)` (`/disk`) and `fat_get_volume_info(1)` (`/disk1`), write distinct files `/disk/MP1.TXT` and `/disk1/MP2.TXT`, read both back verifying no cross-volume mix-up, and clean up both files.

- [ ] **Step 3: Run build and tests to verify failure**

Run: `make -j4 && make test` (and `make test-multipart`)
Expected: `[TEST] MULTIPART: FAIL` or missing `/disk1` mount.

- [ ] **Step 4: Implement `vfs_mount_open_count()` and refactor `src/fs/fat.cpp` onto per-volume `FatVolume*` contexts**

In `src/fs/vfs.cpp`:
- Implement `vfs_mount_open_count(const char* mount_point)` (normalizes path, finds active mount, counts `open_files[f].in_use && open_files[f].mount_index == i`).

In `src/fs/fat.cpp`:
- Expand `FatVolume` to hold `char mount_point[VFS_MAX_PATH];` and `bool gpt;`. Store pool `FatVolume fat_volumes[FAT_MAX_VOLUMES];`.
- Keep the three 512B scratch buffers (`fat_sector`, `fat_dir`, `fat_data`) static in `fat.cpp`, guarded by `vfs_lock()` on every public `fat_*` entry point (`fat_get_volume_info`, `fat_get_disk_info`, `fat_mount_at`, `fat_unmount_at`, and all VFS callbacks).
- Refactor every internal helper (`fat_read_lba`, `fat_write_lba`, `fat_cluster_bytes`, `fat_fat_get`, `fat_fat_set`, `fat_alloc_cluster`, `fat_free_chain`, `fat_scan_dir`, `fat_lookup`, `fat_write_file_impl`, `fat_unlink_impl`, `fat_mkdir_impl`, `fat_vfs_*`, `fat_free_bytes`, etc.) to accept `FatVolume* vol` (obtaining `(FatVolume*)fs_ctx` in all `fat_vfs_*` callbacks and validating `vol != 0 && vol->mounted`).
- Implement `fat_mount_at(...)` (allocates free `FatVolume` slot, validates BPB + bounds, mounts at `mount_point` via `vfs_mount(mount_point, &fat_vfs_ops, vol)`).
- Implement `fat_unmount_at(const char* mount_point)` (acquires `vfs_lock` or checks `vfs_unmount(mount_point)` first: calls `vfs_unmount(mount_point)` which rejects open handles; on success marks `vol->mounted = false` and calls `block_cache_invalidate(vol->device)`).
- Update `fat_init()`: loops over all `block_get(0..block_count()-1)` and `partition_scan()` entries; mounts first valid FAT partition at `"/disk"`, then `"/disk1"`, `"/disk2"`, `"/disk3"` up to `FAT_MAX_VOLUMES`. Do NOT abort scanning on one bad BPB if other valid FAT partitions exist.
- Implement `fat_volume_count()`, `fat_get_volume_info(index, out_info)` (dense active indexing), and `fat_get_disk_info(out_info)` (prefers `"/disk"`, falls back to first active volume).

- [ ] **Step 5: Update boot banner (`main.cpp`) and shell commands (`disk`, `mount`, `umount`)**

In `src/kernel/main.cpp:145-167`:
- Print primary `/disk` line with exact existing format (`Disk: FAT32 mounted at /disk (...)`) and loop over any extra volumes (`1..fat_volume_count()-1`) printing `Disk: FAT... mounted at /disk1 (...)`.
In `src/kernel/shell.cpp`:
- Update `shell_cmd_disk()` to iterate `0..fat_volume_count()-1` and print details for every mounted FAT volume (plus `BlockStats` & `BlockCacheStats`).
- Add `mount` (no args: lists block devices & scanned partitions; `mount <dev_name> <part_idx> <mount_point>`: calls `fat_mount_at`) and `umount <mount_point>` (calls `fat_unmount_at`) commands, plus `help` entries.

- [ ] **Step 6: Verify build and all 5 QEMU suites**

Run:
- `make -j4` (0 warnings)
- `make test`
- `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
- `make test-gpt`
- `make test-ahci`
- `make test-multipart`
Expected: all 5 QEMU suites pass (`TEST PASS`), including `[TEST] MULTIPART: PASS` and `/disk` + `/disk1` read/write.

- [ ] **Step 7: Commit Phase 3**

```bash
git add src/fs/vfs.h src/fs/vfs.cpp src/fs/fat.h src/fs/fat.cpp src/kernel/main.cpp src/kernel/shell.cpp src/kernel/selftest.cpp tools/mkfat.cpp Makefile tools/serial-test.sh
git commit -m "feat(fs): support mounting multiple FAT partitions"
```

---

### Task 4: FAT Long File Name (Phase 4)

**Files:**
- Modify: `src/fs/fat.cpp:10-45,348-738,789-1127,1211-1351`
- Modify: `src/kernel/selftest.cpp:1699-1878`
- Modify: `tools/serial-test.sh:118,198`

**Interfaces:**
- Consumes: `FatVolume*` multi-volume infrastructure from Task 3; `VFS_MAX_NAME` (`100`) from `src/fs/vfs.h`.
- Produces:
  - Full VFAT LFN read/lookup/create/mkdir/unlink support in `src/fs/fat.cpp` for filenames up to `VFS_MAX_NAME - 1` (99) characters.
  - `FatEntry` tracks `lfn_start_sector`, `lfn_start_slot`, `lfn_entry_count` alongside the SFN slot (`sector_index`, `slot`).

- [ ] **Step 1: Write failing LFN tests in `selftest.cpp` and update `tools/serial-test.sh`**

In `src/kernel/selftest.cpp`, add `test_fat_lfn()` (wired into `test_fat()` or as `[TEST] FAT_LFN: PASS/FAIL` under `run_fs`):
- Create, stat, readdir, read, and unlink a mixed-case long file with spaces: `"/disk/My Long Test File.txt"` and a long directory `"/disk/Long Directory Name"`. Verify `vfs_readdir("/disk", ...)` returns exact preserved case `"My Long Test File.txt"`, and case-insensitive lookup `"/disk/my long test file.txt"` opens it.
- **8.3 alias collision test (Review Focus #4):** Create `"/disk/very_long_prefix_alpha.txt"` and `"/disk/very_long_prefix_beta.txt"`; verify both exist simultaneously, have distinct content, and both `VERY_L~1.TXT` and `VERY_L~2.TXT` (or their exact generated SFN aliases) resolve cleanly without overwriting each other.
- **Boundary & invalid name tests:** Verify a 99-char filename succeeds, a 100-char filename (`>= VFS_MAX_NAME`) is rejected, and names with illegal chars (`*`, `?`, `:`, `<`, `>`) or trailing dots/spaces only are rejected.
- **Directory cluster growth test:** Create enough long-named entries (>16 slots, e.g. 6 files with ~30-char names requiring ~24 slots) inside a subdirectory `"/disk/LFNDIR"` to force allocating a 2nd directory cluster; verify all files read back and `unlink` cleans them all up so `vfs_unlink("/disk/LFNDIR")` succeeds.
- **Corrupt LFN fallback test (Review Focus #4):** Using `block_read`/`block_write` (with `fat_get_disk_info` to locate `/disk/LFNDIR` or a scratch SFN entry on disk, or corrupting 1 checksum byte in an LFN slot), verify `vfs_readdir` discards the mismatched LFN and falls back to the SFN 8.3 name, then unlink cleanly.
In `tools/serial-test.sh`:
- Replace lines 118 / 198 (`toolongname.txt` expected failure) with:
  - `mkfile /disk/long_file_name_test.txt lfn_ok` -> `cat /disk/long_file_name_test.txt` (`lfn_ok`) -> `ls /disk` (`long_file_name_test.txt`) -> `rm /disk/long_file_name_test.txt`
  - `mkfile /disk/bad*name.txt x` -> assert `mkfile: '/disk/bad*name.txt': write failed`.

- [ ] **Step 2: Run build and tests to verify LFN tests fail**

Run: `make -j4 && make test`
Expected: `[TEST] FAT_LFN: FAIL` (and `serial-test.sh` fails on `long_file_name_test.txt`).

- [ ] **Step 3: Implement LFN validation, parsing, checksum, and SFN alias generation in `src/fs/fat.cpp`**

- Raise `FAT_NAME_MAX` to `VFS_MAX_NAME` (`100`). To keep stack usage safe across `FAT_MAX_COMPONENTS = 8`, avoid large nested arrays if unnecessary or keep `8 * 100 = 800` bytes inside `fat_split_path` callers (verify stack budget: kernel task stack `TASK_STACK_WORDS` in `task.h` is at least 4 KiB; let's prefer a static scratch `fat_path_parts[FAT_MAX_COMPONENTS][FAT_NAME_MAX]` guarded by `vfs_lock()`, which uses only 800 bytes of BSS and zero stack pressure!).
- Implement `fat_lfn_valid_name(const char* name)` (1..99 printable ASCII `0x20..0x7E`, not `.` or `..`, not all spaces/dots, no `\ / : * ? " < > |`).
- Implement `fat_lfn_checksum(const unsigned char sfn[11])`: standard `sum = ((sum & 1) ? 0x80 : 0) + (sum >> 1) + sfn[i]`.
- Implement `fat_to_83_exact(const char* name, unsigned char out[11])` (strict lossless 8.3 uppercase match) and `fat_generate_83_alias(FatVolume* vol, unsigned int dir_cluster, bool dir_is_root, const char* lfn, unsigned char out_sfn[11])` (builds uppercase stripped basis + `~N` for `N = 1..999`, scanning directory to guarantee uniqueness against existing SFNs).
- Update `fat_scan_dir()`, `fat_vfs_readdir()`, and `fat_vfs_entry_count()`:
  - Maintain an LFN accumulator struct (`expected_seq`, `checksum`, `valid`, `lfn_start_sector`, `lfn_start_slot`, `lfn_entry_count`, `char buf[FAT_NAME_MAX]`).
  - On `attr == 0x0F && raw[0] != 0xE5`: parse sequence (`raw[0] & 0x1F`, `0x40` last-entry bit), verify `raw[12] == 0`, `fat_rd16(raw + 26) == 0`, and consistent checksum/descending sequence (`N -> 1`); extract 13 UCS-2 code units (`1..10`, `14..25`, `28..31`), mapping `0x0020..0x007E` to ASCII (non-ASCII `> 0x7E` mapped to `'_'`). Any sequence break resets the accumulator.
  - On SFN entry (`!fat_is_skippable(raw)`): if accumulator completed down to `seq == 1` and `checksum == fat_lfn_checksum(raw)`, use reconstructed LFN (and record `lfn_start_*`/`lfn_entry_count`); otherwise discard accumulator and fall back to `fat_format_name(raw, ...)`.
  - Match `fat_scan_dir()` case-insensitively against reconstructed LFN OR exact 8.3 SFN.

- [ ] **Step 4: Implement contiguous slot allocation, directory growth, LFN creation, and LFN+SFN deletion**

- Replace `fat_find_free_slot()` with `fat_find_free_run(FatVolume* vol, unsigned int first_cluster, bool is_root, unsigned int needed_slots, unsigned int* out_sector, unsigned int* out_slot)`:
  - Scans contiguous `0xE5` or `0x00` slots (note: a `0x00` slot means itself plus all subsequent slots in the directory sector/cluster chain are free, or span sector boundaries cleanly using linear `(sector_index * 16 + slot)` indexing).
  - If existing directory sectors lack `needed_slots` contiguous slots and `!is_root || vol->is_fat32`, allocate and zero a new cluster, link it onto the directory's FAT chain (`fat_fat_set` on the tail cluster), and return the first free slot of the new cluster! (FAT16 root directory stays fixed-size and returns `false` if full.)
- Update `fat_write_file_impl()` and `fat_mkdir_impl()`:
  - If `exists` in `fat_write_file_impl()`: update SFN cluster & size in place (keep LFN intact).
  - If creating new entry: check `fat_to_83_exact()`; if lossless 8.3 uppercase, `needed_slots = 1`; else generate unique 8.3 SFN alias, compute checksum, `needed_slots = 1 + (name_len + 12) / 13`.
  - Reserve `needed_slots` via `fat_find_free_run()`; write LFN slots `(count | 0x40)` down to `1` then the SFN slot. On any mid-write failure before SFN is committed, mark written LFN slots back to `0xE5` and free allocated data/dir clusters.
- Update `fat_unlink_impl()`: mark SFN slot AND all `entry.lfn_entry_count` preceding LFN slots with `0xE5`, then free the cluster chain.

- [ ] **Step 5: Run build and all 5 QEMU suites**

Run:
- `make -j4` (0 warnings)
- `make test`
- `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
- `make test-gpt`
- `make test-ahci`
- `make test-multipart`
Expected: `[TEST] FAT_LFN: PASS`, `[TEST] FAT: PASS`, and all 5 QEMU suites pass (`TEST PASS`).

- [ ] **Step 6: Commit Phase 4**

```bash
git add src/fs/fat.cpp src/kernel/selftest.cpp tools/serial-test.sh
git commit -m "feat(fat): add VFAT long file name read, write and unlink support"
```

---

### Task 5: Filesystem Consistency (`fat_fsck`) (Phase 5)

**Files:**
- Modify: `src/fs/fat.h:1-46`, `src/fs/fat.cpp` (or create `src/fs/fat_fsck.cpp` sharing internal `FatVolume` header/helpers)
- Modify: `src/kernel/shell.cpp:809-835,1725-1755`
- Modify: `src/kernel/selftest.cpp:1699-1988`
- Modify: `tools/serial-test.sh`

**Interfaces:**
- Consumes: `FatVolume` pool, `fat_read_lba()`, `fat_write_lba()`, `fat_fat_get()`, `fat_fat_set()`, `fat_lfn_checksum()` (`fs/fat.cpp`), `vfs_lock()`, `vfs_mount_open_count()` (`fs/vfs.h`), `kmalloc()`/`kfree()` (`mm/heap.h`), `block_cache_invalidate()` (`drivers/block_cache.h`).
- Produces:
  - In `src/fs/fat.h`:
    ```cpp
    struct FatFsckReport
    {
        bool clean;
        unsigned int fat_mismatch_count;
        unsigned int out_of_range_entries;
        unsigned int cycle_count;
        unsigned int cross_link_count;
        unsigned int size_mismatch_count;
        unsigned int bad_dir_entries;
        unsigned int orphan_clusters;
        unsigned int repaired_count;
    };

    bool fat_fsck(const char* mount_point, bool repair, FatFsckReport* report);
    ```

- [ ] **Step 1: Write failing `fat_fsck` tests in `selftest.cpp` and declare API stub**

Add `FatFsckReport` and `fat_fsck()` declaration to `src/fs/fat.h` with a stub returning `false`.
Add `test_fat_fsck()` in `src/kernel/selftest.cpp` (wired under `run_fs` as `[TEST] FAT_FSCK: PASS/FAIL`):
- **Baseline clean check:** `fat_fsck("/disk", false, &rep)` returns `true` and `rep.clean == true`.
- **Open-handle refusal (Review Focus #5):** Open a file on `/disk`, assert `fat_fsck("/disk", true, &rep)` returns `false`, close the file.
- **Safe-repair corruption-injection test:**
  1. Read BPB at `disk_info.part_lba` via `block_read()` to locate FAT1, FAT2, `first_data_sector`, and `root_cluster`/`root_dir_sectors`.
  2. Create a 2-cluster file `/disk/FSCKTST.BIN` (`cluster_bytes * 2` bytes).
  3. Inject 4 safe corruptions directly on disk/FAT via `block_read()`/`block_write()` followed by `block_cache_invalidate(disk_info.device)`:
     - Set one free cluster's FAT1+FAT2 entry to EOC (orphan cluster).
     - Corrupt one entry in FAT2 so FAT1 != FAT2.
     - Inflate `/disk/FSCKTST.BIN`'s SFN directory entry `file_size` by `+500` bytes past `2 * cluster_bytes`.
     - Write a detached orphan LFN slot (`0x41`, `attr=0x0F`) right before an empty `0x00` slot.
  3. Call `fat_fsck("/disk", false, &rep)` -> assert `!rep.clean`, `rep.orphan_clusters >= 1`, `rep.fat_mismatch_count >= 1`, `rep.size_mismatch_count >= 1`, `rep.bad_dir_entries >= 1`.
  4. Call `fat_fsck("/disk", true, &rep)` -> assert `rep.repaired_count >= 4`, then call `fat_fsck("/disk", false, &rep)` -> assert `rep.clean == true`, then `vfs_unlink("/disk/FSCKTST.BIN")`.
- **Unsafe-structural cycle test (Review Focus #5):**
  1. Create a 2-cluster file `/disk/CYCLE.BIN`, find its two clusters `A -> B`, and overwrite FAT entry `B` from `EOC` to `A` (forming cycle `A -> B -> A`), plus mark 1 separate free cluster `C` as orphan EOC.
  2. Call `fat_fsck("/disk", false, &rep)` -> assert `!rep.clean` and `rep.cycle_count >= 1`.
  3. Call `fat_fsck("/disk", true, &rep)` -> assert `rep.clean == false` and cluster `C` was NOT freed (`orphan_clusters` preserved because a structural cycle exists!).
  4. Clean up `B = EOC`, `C = 0`, `vfs_unlink("/disk/CYCLE.BIN")`, and assert `fat_fsck("/disk", false, &rep)` returns `rep.clean == true`.

- [ ] **Step 2: Run build and tests to verify failure**

Run: `make -j4 && make test`
Expected: `[TEST] FAT_FSCK: FAIL`.

- [ ] **Step 3: Implement 3-pass `fat_fsck()` in `src/fs/fat.cpp` (keep clean modular helpers)**

In `src/fs/fat.cpp` (or split shared volume helpers cleanly if `fat.cpp` exceeds ~2000 lines, keeping `FatVolume` accessible):
- Acquire `vfs_lock()`; locate active `FatVolume* vol` matching normalized `mount_point`.
- If `repair && vfs_mount_open_count(vol->mount_point) > 0`: unlock and return `false`.
- Allocate a 4-bit-per-cluster (nibble) state array via `kmalloc((vol->cluster_count + 2 + 1) / 2)` (~64 KiB for 130k clusters), zero-initialized (`0 = UNVISITED`, `1 = IN_CURRENT_CHAIN`, `2 = VISITED_DONE`, `3 = CROSS_LINKED`). Ensure `kfree()` runs on every return path!
- **Pass 1 (FAT table parity & bounds):**
  - Walk FAT1 sectors (`0..vol->fat_sectors-1`); if `vol->fat_count == 2`, read matching FAT2 sector: compare entries `2..vol->cluster_count+1`. On mismatch, `report->fat_mismatch_count++`; if `repair`, write FAT1's entry into FAT2 sector and flush FAT2 sector (`report->repaired_count++`).
  - For each non-zero FAT1 entry not EOC (`>= 0xFFF8` / `>= 0x0FFFFFF8`) and not bad (`0xFFF7` / `0x0FFFFFF7`) that is `< 2` or `>= vol->cluster_count + 2`, increment `report->out_of_range_entries++`.
- **Pass 2 (Iterative directory tree walk):**
  - Use an explicit small stack (`struct DirFrame { unsigned int first_cluster; bool is_root; unsigned int parent_cluster; } frames[FAT_MAX_COMPONENTS * 4]`) with a max depth guard so cyclic subdirectories cannot overflow the kernel stack.
  - Validate LFN sequences alongside each SFN entry: if an LFN sequence is interrupted (orphan LFN before `0x00`/`0xE5`/mismatched checksum), increment `report->bad_dir_entries++` and record its slot range (capped array, e.g. up to 32 slots, or re-scan if needed) so Pass 3 can mark them `0xE5` when `repair` is safe.
  - For `.` and `..` in non-root directories, verify cluster pointers (`.` == `dir_cluster`, `..` == `parent_cluster` or `0` for FAT16 root / `root_cluster` for FAT32 root); increment `report->bad_dir_entries++` if wrong (report-only).
  - For each file/dir SFN entry: walk its cluster chain using the 4-bit state map:
    - If state is `IN_CURRENT_CHAIN`: increment `report->cycle_count++`, mark `chain_broken = true`, stop walking chain.
    - If state is `VISITED_DONE` or `CROSS_LINKED`: set state to `CROSS_LINKED`, increment `report->cross_link_count++`, mark `chain_broken = true`, stop walking chain.
    - If next cluster is out-of-range (and not EOC): mark `chain_broken = true` (already counted in Pass 1).
    - Otherwise set state to `IN_CURRENT_CHAIN`; after finishing the chain, promote `IN_CURRENT_CHAIN` clusters in that chain to `VISITED_DONE`.
    - Check `file_size` for regular files: if `!chain_broken`, check `(size == 0 && first_cluster != 0) || (size > 0 && (first_cluster == 0 || size > chain_clusters * cluster_bytes || size <= (chain_clusters - 1) * cluster_bytes))`. If mismatched, `report->size_mismatch_count++`; if `repair`, clamp `size` down to `chain_clusters * cluster_bytes` (or `0` if `first_cluster == 0`) in the SFN directory entry (`report->repaired_count++`).
- **Pass 3 (Orphan clusters & safe repair):**
  - Scan clusters `2..vol->cluster_count+1`: any cluster whose FAT1 entry is non-zero (and not marked bad) with state `UNVISITED` increments `report->orphan_clusters++`.
  - Only if `repair && report->cycle_count == 0 && report->cross_link_count == 0 && report->out_of_range_entries == 0`:
    - Free orphan clusters in FAT (`0`) (`report->repaired_count++`), and mark any recorded orphan LFN slots `0xE5` (`report->repaired_count++`).
- Track `unrepaired_errors` (all `out_of_range_entries`, `cycle_count`, `cross_link_count`, invalid `.`/`..` `bad_dir_entries`, plus any safe errors when `repair == false` or when unsafe errors blocked repair) and set `report->clean = (unrepaired_errors == 0)` while keeping all 7 error counters showing what was detected.

- [ ] **Step 4: Add `fsck` shell command and update `tools/serial-test.sh`**

In `src/kernel/shell.cpp`:
- Add `fsck [mount_point] [-r|--repair]` command (and `help` entry) printing every `FatFsckReport` field clearly and `CLEAN` / `DIRTY`.
In `tools/serial-test.sh`:
- Run `fsck /disk` and assert `CLEAN` plus `[TEST] FAT_FSCK: PASS`.

- [ ] **Step 5: Run full verification across all 5 QEMU suites**

Run:
- `make -j4` (0 warnings)
- `make test`
- `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`
- `make test-gpt`
- `make test-ahci`
- `make test-multipart`
Expected: all 5 QEMU suites pass (`TEST PASS`), `FIRST_FREE == LAST_FREE`, `[TEST] FAT_FSCK: PASS`, `SELFTEST_ALL_PASS`.

- [ ] **Step 6: Commit Phase 5 & update knowledge graph**

```bash
graphify update .
git add src/fs/fat.h src/fs/fat.cpp src/kernel/shell.cpp src/kernel/selftest.cpp tools/serial-test.sh
git commit -m "feat(fat): add 3-pass FAT consistency checker and fsck command"
```
