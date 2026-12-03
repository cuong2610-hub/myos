# Storage Hardening Architecture & Phased Plan (MyOS v3.0.x)

## Intent & Why

MyOS `v3.0.0` already has a working storage stack: ATA PIO (`ata0..ata3`), AHCI SATA (`ahci0..ahci3`), a 64-bit LBA `BlockDevice` abstraction, MBR + GPT partition parsing, and FAT16/FAT32 read/write mounted at `/disk` via VFS.

Before moving to the next major milestones (`x86_64` long mode / `v3.1` hardware drivers), the current storage stack needs reliability and usability hardening across five capabilities:

1. **Storage error recovery** — bounded timeouts, retries, and controller/port reset on I/O errors.
2. **Cache layer** — sector/block caching to cut redundant disk reads across partition scans, FAT lookups, and directory traversal.
3. **Multiple partitions** — mounting more than one FAT partition simultaneously.
4. **FAT Long File Name (LFN)** — reading, creating, listing, and deleting long filenames on FAT16/FAT32.
5. **Filesystem consistency** — checking (and optionally repairing) FAT structural consistency.

Because storage bugs are difficult to isolate when multiple layers change at once, this document defines a **single unified architecture** upfront, designed to be implemented and verified **sequentially in 5 small phases**, from the bottom of the stack upward.

---

## Goals, Non-Goals, and Anti-Goals

### Goals
- **Phase 1 (Error Recovery):** Replace pure spin timeouts (when interrupts are enabled) with PIT-tick deadlines, add bounded command retries and ATA channel / AHCI port reset recovery, expose recovery statistics, and test error/timeout paths via fault injection.
- **Phase 2 (Cache Layer):** Add a shared, heap-backed LRU Write-Through sector cache underneath `block_read()` / `block_write()`, with invalidation hooks on device reset/error and cache hit/miss stats.
- **Phase 3 (Multiple Partitions):** Remove global `fat_vol` state from `fat.cpp`, support multiple `FatVolume` instances via VFS `fs_ctx`, raise `VFS_MAX_MOUNTS` to 8, auto-mount all valid FAT partitions (`/disk`, `/disk1`, ...), and add `mount` / `umount` shell commands.
- **Phase 4 (FAT LFN):** Support VFAT LFN entries (up to 99 characters matching `VFS_MAX_NAME = 100`) across `open`, `stat`, `readdir`, `write_file`, `mkdir`, and `unlink`, including unique 8.3 alias generation (`NAME~N.EXT`) and LFN checksum verification.
- **Phase 5 (Filesystem Consistency):** Add `fat_fsck` to verify FAT1/FAT2 parity, cluster bounds, cycles, cross-linked chains, directory entry integrity, file-size vs chain-length match, and orphan clusters; default to safe read-only check with an explicit repair mode.

### Non-Goals
- Write-back / dirty-buffer caching or a background flusher daemon (deferred until OS-wide `sync` and clean shutdown exist).
- Full UTF-8 / non-ASCII Unicode rendering (MyOS console/serial uses 7-bit ASCII; LFN UCS-2 code units map ASCII `0x20..0x7E` directly and handle unsupported non-ASCII cleanly).
- Hotplug device attach/detach, AHCI NCQ, interrupt-driven DMA, or >4 GiB 64-bit FAT partition arithmetic (remains 32-bit LBA offset/size inside `FatVolume` until the x86_64 port).
- Changing `MYOS_VERSION_STRING` or implementing x86_64 long mode (covered by separate specs).

### Anti-Goals
- **No BSS bloat:** Static `.bss` must remain well below the `0x88000` PMM bitmap ceiling enforced by `linker.ld`. Cache buffers must be allocated from the kernel heap (`kmalloc`) or physical pages.
- **No IRQ starvation:** Retries, resets, cache lookups, and `fsck` scans must never hold interrupts disabled across disk I/O or long loops; maintain strict lock hierarchy `vfs_lock -> block_cache_lock -> driver_lock` (ATA channel / AHCI lock) and never acquire locks in reverse.
- **No regression to existing `/disk` contract:** The first FAT partition must still mount at `/disk`, and `tools/serial-test.sh` memory-leak checks (`FIRST_FREE == LAST_FREE` around shell + `selftest all`) must remain invariant.

---

## Constraints Observed in the Codebase

1. **Early boot runs with `IF == 0`:** In `src/kernel/main.cpp`, `fat_init()` (which calls `block_init()`) executes *before* `init_tasks()` and `sti`. Therefore `timer_ticks` does not increment during boot-time disk probing. Any PIT-based timeout helper MUST check `(read_eflags() & 0x200) != 0` and fall back to a bounded spin loop when interrupts are disabled.
2. **Heap capacity (`src/mm/paging.h`, `src/mm/heap.cpp`):** `init_heap()` and `init_paging()` run before `fat_init()`. Heap spans `HEAP_START` (`0x01000000`) to `PAGE_TABLE_SCRATCH` (`0x013FF000`) (~4 MiB = 1023 pages of 4 KiB). A 64–128 sector cache (32–64 KiB = 8–16 pages) fits easily without starving user processes.
3. **Existing `VFS` limits (`src/fs/vfs.h`):** `VFS_MAX_MOUNTS` is currently `4` (with `/` used by initrd USTAR), `VFS_MAX_NAME` is `100`, `VFS_MAX_DIR_ENTRIES` is `24`.
4. **Test expectations (`tools/serial-test.sh`):** Currently asserts `mkfile /disk/toolongname.txt x` fails (`long 8.3 name rejected`). Phase 4 will explicitly update that test to verify LFN creation/reading/deletion instead, while keeping invalid-character / over-99-char rejection tests.
5. **No `libgcc` 64-bit division:** Kernel is freestanding 32-bit C++ (`-m32 -march=i386`); avoid `uint64_t /` and `%` in kernel code.

---

## Approaches Considered

- **Approach A (Chosen): Bottom-Up Layered Architecture with Write-Through LRU Cache & Sequential 5-Phase Rollout**
  - Put error recovery in `ata`/`ahci` + `block`, put a Write-Through LRU sector cache in `block` (shared by `partition` and `fat`), refactor `FatVolume` for multi-partition, add VFAT LFN on top of `FatVolume`, and finish with `fat_fsck`.
  - *Trade-off:* Write-Through writes hit disk immediately rather than coalescing dirty writes, trading some sequential write speed for crash-consistency parity with existing `FLUSH CACHE` guarantees and simpler failure isolation.
- **Approach B (Rejected): FAT-Internal Cache & Top-Down Order**
  - Build multi-partition/LFN/`fsck` first and cache only FAT/dir sectors inside `fat.cpp`.
  - *Trade-off:* Partition scanning wouldn't share the cache, and driver timeouts/errors during early LFN/multi-partition testing would blur driver bugs with filesystem bugs.
- **Approach C (Rejected): Write-Back Cache + Auto-Repair on Boot**
  - Buffer dirty sectors in RAM until eviction/`sync` and auto-fix FAT errors during `fat_init()`.
  - *Trade-off:* Higher write throughput, but unsafe without OS-level `sync`/shutdown lifecycle and risks silently corrupting partially written structures on boot.

---

## Detailed Unified Design (Decided How)

```
+---------------------------------------------------------------+
|                Shell / Syscalls / Userland                    |
|   (disk, mount, umount, fsinfo, fsck, ls, cat, mkfile, ...)   |
+---------------------------------------------------------------+
                              |
+---------------------------------------------------------------+
|                    VFS (vfs.h / vfs.cpp)                      |
|      VFS_MAX_MOUNTS = 8, vfs_lock(), per-mount fs_ctx         |
+---------------------------------------------------------------+
                              |
+---------------------------------------------------------------+
|        FAT Driver (fat.h / fat.cpp) + Consistency (fsck)      |
|  - FatVolume pool (up to FAT_MAX_VOLUMES = 4)                 |
|  - VFAT LFN + 8.3 alias generator + checksums                 |
|  - fat_fsck(vol, repair, report)                              |
+---------------------------------------------------------------+
                              |
+---------------------------------------------------------------+
|       Partition Layer (partition.cpp, mbr.cpp, gpt.cpp)       |
+---------------------------------------------------------------+
                              |
+---------------------------------------------------------------+
|       Block Layer + Cache (block.h / block.cpp / cache)       |
|  - LRU Write-Through sector cache (heap-backed, invalidation) |
|  - Bounded retry / bypass / stats                             |
+---------------------------------------------------------------+
                              |
+---------------------------------------------------------------+
|       Controller Drivers (ata.cpp, ahci.cpp)                  |
|  - PIT-tick + fallback spin timeouts, retry, SRST / COMRESET  |
|  - Fault-injection test hooks                                 |
+---------------------------------------------------------------+
```

### Phase 1: Storage Error Recovery (`ata`, `ahci`, `block`)

1. **Dual-mode Timeout Helper (shared pattern or small helper in drivers):**
   - `TIMER_FREQUENCY` is `100` Hz (10 ms/tick).
   - Define `STORAGE_IO_TIMEOUT_TICKS = 50` (500 ms) for normal PIO/DMA commands and `STORAGE_RESET_TIMEOUT_TICKS = 100` (1000 ms) for controller/port resets.
   - When `(read_eflags() & 0x200) != 0` and `scheduler_enabled`: poll register, if not ready call `task_yield()` (or `asm volatile("pause")` when waiting microsecond-scale transitions before yielding), fail if `(unsigned int)(timer_ticks - start_tick) >= timeout_ticks`. Also cap spin iterations if `timer_ticks` is unchanged for safety.
   - When `IF == 0` (early boot): fall back to bounded spin counter (`4000000U`).
2. **ATA Recovery (`src/drivers/ata.cpp`):**
   - Extract single-attempt transfer helper `ata_transfer_once(...)`.
   - On failure (timeout, `ERR` bit `0x01`, or `DF` bit `0x20`): perform an ATA channel software reset (`ata_reset_bus(bus)`): write `0x04` (SRST | nIEN=0) to `ctrl` (`0x3F6`/`0x376`), delay >= 5 us (400ns loop), clear SRST (`0x00`), wait for `BSY` clear with `ata_wait_idle()`. Re-select the drive before retry.
   - `ata_transfer()` retries up to `ATA_MAX_RETRIES = 2` (total 3 attempts) while holding the channel lock cleanly and releasing it on every exit path.
3. **AHCI Recovery (`src/drivers/ahci.cpp`):**
   - On `ahci_command()` failure (`IS_TFES`, `TFD_ERR`, `DF`, or CI timeout): clear `PxIS`/`PxSERR`, stop port (`CMD_ST = 0`, wait `CMD_CR == 0`, `CMD_FRE = 0`, wait `CMD_FR == 0`).
   - If the command timed out or `TFES` occurred, issue a port COMRESET (`PxSCTL.DET = 1`, brief delay, `DET = 0`, wait for `PxSSTS.DET == 3` with timeout) and restart port (`ahci_port_start()`).
   - `ahci_transfer()` retries each failed sector transfer up to `AHCI_MAX_RETRIES = 2` (total 3 attempts) under `ahci_lock()`.
4. **Block-layer Stats, Reset Generation & Fault Injection:**
   - Track per-`BlockDevice` or global recovery stats (`read_retries`, `write_retries`, `resets`, `io_errors`) queryable via `block_get_stats()` and printed in `disk` or `selftest`.
   - *[Architect call]* Each `BlockDevice` exposes a `reset_gen` / channel-reset counter (or `block_get_reset_gen(const BlockDevice*)` querying driver bus/port reset counts). When an ATA channel resets (`ata_reset_bus(bus)`), the shared bus reset generation increments for **both** drives on that channel (`ata0`/`ata1` or `ata2`/`ata3`). Drivers NEVER call back into `block_cache` while holding `driver_lock`.
   - Provide test-only fault-injection hooks (e.g., `ata_test_fail_next(count)` / `ahci_test_fail_next(count)` or `block_test_inject_error(...)`) so `test_fat` / `test_storage` can verify:
     - Single transient failure succeeds via retry without failing caller.
     - Persistent failure (> max retries) cleanly fails, triggers reset, leaves locks unlocked, and returns `false` without corrupting data.
     - Note: `block_transfer()` must return `false` cleanly if any chunk fails after driver retries.

### Phase 2: Cache Layer (`block_cache` inside `src/drivers/block.cpp` or `src/drivers/block_cache.h/.cpp`)

1. **Placement & Interface:**
   - Integrated into `block_read()` / `block_write()` (transparent to `partition_scan()`, `mbr`, `gpt`, and `fat`), plus explicit helpers:
     - `block_cache_init()` (idempotent, allocates cache descriptors + 512B sector pool via `kmalloc` once heap is ready; if called before heap init, `block_read`/`block_write` safely bypass cache until `block_cache_init()` runs).
     - `block_cache_invalidate(const BlockDevice* device)` (called on explicit `fsck`/unmount, and automatically by `block_read()`/`block_write()` after `device->read()`/`device->write()` returns if the device's `reset_gen` changed — keeping strict lock order `vfs_lock -> block_cache_lock -> driver_lock` without driver callbacks). When an ATA channel resets, both sibling drives on that channel observe the updated bus `reset_gen` and get invalidated.
     - `block_cache_stats(BlockCacheStats* out)` (`hits`, `misses`, `writes`, `invalidations`, `capacity`).
2. **Capacity & Layout:**
   - Cache slot count: `BLOCK_CACHE_SECTORS = 128` (64 KiB data = 16 pages, plus small descriptor array ~3 KiB = 1 page; total 17 heap pages, initialized at boot during `block_init()`/`fat_init()` so `FIRST_FREE == LAST_FREE` in shell memory-leak tests remains unchanged).
   - Each slot stores: `bool valid`, `const BlockDevice* device`, `unsigned long long lba`, `unsigned int last_used` (monotonic counter for LRU), and pointer to its 512B buffer.
3. **Policy: Write-Through + Read-Ahead (Bounded):**
   - **Read (`block_read`):** For each requested sector `(device, lba)`:
     - Look up in cache under `block_cache_lock()`. On **hit**, update `last_used` and copy 512B to caller buffer.
     - On **miss**, release cache lock (or hold cache lock? Lock order: `vfs_lock -> block_cache_lock -> driver_lock`; if `block_cache_lock` is held across `device->read()`, no driver ever calls back into `block_cache`, so lock order is strictly acyclic!). Better yet: read contiguous missing sectors (e.g., up to `min(remaining, device->max_request)` or a small read-ahead of 4 sectors on sequential single-sector reads bounded by device size) into temporary/cache slots and return data.
     - If `device->read()` fails, do NOT insert/keep stale data in cache; return `false`.
   - **Write (`block_write`):**
     - Policy is **Write-Through**: write directly via `device->write()` first.
     - If `device->write()` **succeeds**, update any matching cached sector(s) in-place (or insert if desired) with the newly written bytes.
     - If `device->write()` **fails**, **invalidate** all cached sectors overlapping `(device, lba .. lba+count-1)` so the cache never holds un-persisted data pretending to be on disk, and return `false`.
4. **Concurrency & Safety:**
   - `block_cache_lock()` / `block_cache_unlock()` uses the exact same `irq_save` + `task_yield` pattern as `vfs_lock()`.
   - Cache never buffers dirty data across calls, so crash safety matches raw `FLUSH CACHE` writes.

### Phase 3: Multiple Partitions (`fat.h/.cpp`, `vfs.h`, `shell.cpp`, `main.cpp`)

1. **Multi-Volume FAT State:**
   - Define `FAT_MAX_VOLUMES = 4` in `fat.h` (and bump `VFS_MAX_MOUNTS` in `src/fs/vfs.h` from `4` to `8`: `/` + up to 4 FAT mounts + headroom).
   - Move `FatVolume` definition into an internal pool `FatVolume fat_volumes[FAT_MAX_VOLUMES]` (each `FatVolume` is ~100 bytes + small per-volume scratch or shared VFS-locked scratch buffers — note: since `vfs_lock()` serializes VFS callbacks, per-volume or shared 512B scratch buffers work; moving the three 512B scratch buffers `fat_sector`, `fat_dir`, `fat_data` per-volume or keeping them guarded by `vfs_lock()` must be explicit: keeping them shared under `vfs_lock()` or 1 set per volume costs at most `4 * 1536 = 6 KiB`, and keeping them shared under `vfs_lock()` costs 0 extra BSS and stays 100% safe as long as every public `fat_*` function acquires `vfs_lock()`). Let's state explicitly: keep scratch buffers guarded by `vfs_lock()`, and refactor EVERY internal helper in `fat.cpp` to take `FatVolume* vol` instead of touching global `fat_vol`!
   - *[Architect call]* `fat_volume_count()` and `fat_get_volume_info(unsigned int index, FatDiskInfo* out_info)` use dense active-volume indexing (`0..fat_volume_count()-1`, matching `vfs_get_mount_info()`), with `char mount_point[VFS_MAX_PATH]` added to `FatDiskInfo`.
   - `fat_get_disk_info(FatDiskInfo* out_info)` remains backward-compatible and looks up the primary `"/disk"` mount (falling back to volume `0` only if `"/disk"` is not mounted).
   - Add `bool fat_mount_at(const BlockDevice* device, unsigned int part_lba, unsigned int part_sectors, bool is_gpt, const char* mount_point);`
   - Add `bool fat_unmount_at(const char* mount_point);` (and `vfs_get_mount_open_count()` / open-handle guard inside `vfs_unmount()` so unmounting a volume with open `VfsFile` handles is rejected).
2. **Auto-Mount Naming & Discovery (`fat_init()`):**
   - Scan all registered `BlockDevice`s in `block_get(0..N-1)` order and all partitions in `partition_scan()` order.
   - For each valid FAT partition (`is_fat`, 32-bit LBA/size fit, `fat_validate_bpb()` passes):
     - Mount the **first** valid FAT partition at `"/disk"`.
     - Mount subsequent valid FAT partitions at `"/disk1"`, `"/disk2"`, `"/disk3"` (up to `FAT_MAX_VOLUMES`), skipping if slot pool or `VFS_MAX_MOUNTS` is full.
     - Note: if a partition fails `fat_validate_bpb()`, continue scanning remaining partitions/devices instead of aborting early (only report `FAT_STATUS_BAD_BPB` if *no* valid FAT partition mounted at all).
3. **VFS & Shell Integration:**
   - `vfs_mount()` currently checks duplicate mount points? Verify/ensure `vfs_mount()` rejects duplicate active mount points and `vfs_unmount()` rejects unmounting if any `open_files[h].mount_index == idx` is still open (`in_use`) — preventing dangling `fs_ctx`!
   - Shell commands:
     - `disk`: keep existing output for primary `/disk` and also list all mounted FAT volumes (`/disk`, `/disk1`, ...) with device, table type, LBA, size, cluster size, and free bytes, plus cache/recovery summary.
     - `mount <dev> <part_idx> <mount_point>` (or `mount` with no args listing available block devices & partitions, and `mount <dev> <part> <path>` mounting it).
     - `umount <mount_point>` (unmounts FAT volume cleanly, invalidates its cache entries or leaves clean, fails if files are open).
   - Boot banner in `main.cpp` keeps exact prefix `Disk: FAT32 mounted at /disk (...)` for primary volume, and if extra volumes mounted, prints additional lines `Disk: FAT... mounted at /disk1 (...)`.
4. **Testing:**
   - Extend `tools/mkfat.cpp` (or add multi-partition mode, e.g. `multipart`) to generate an MBR or GPT disk image containing 2 FAT partitions (e.g. FAT32 + FAT16, or 2x FAT32).
   - Add a `test-multipart` target or `selftest` case verifying simultaneous read/write/readdir across `/disk` and `/disk1`, plus `umount` rejection on open handle and clean `umount` + remount.

### Phase 4: FAT Long File Name (`src/fs/fat.cpp`, `src/fs/fat.h`, `tools/serial-test.sh`)

1. **Name Limits & Character Set:**
   - Raise `FAT_NAME_MAX` from `13` to `VFS_MAX_NAME` (`100`, max 99 chars + NUL).
   - Allow up to 8 path components (`FAT_MAX_COMPONENTS = 8`); note `names[8][100]` on stack would be 800 bytes — acceptable on 4 KiB+ kernel stack, or keep `fat_split_path` indexing offsets into `rel_path` / a smaller workspace to keep kernel stack usage low.
   - Valid LFN characters: printable ASCII (`0x20..0x7E`) excluding FAT illegal characters `\ / : * ? " < > |`, and rejecting empty names, `.` / `..`, or names consisting only of spaces/dots.
   - Case behavior: **case-preserving on creation/readdir, case-insensitive on lookup** (standard FAT/VFAT semantics).
2. **Reading & Scanning LFN Entries:**
   - When scanning a directory (`fat_scan_dir`, `fat_vfs_readdir`, `fat_vfs_entry_count`), buffer consecutive LFN entries (`attr == 0x0F`, `raw[0] != 0xE5`):
     - Sequence number `seq = raw[0] & 0x1F`; `raw[0] & 0x40` marks the last (highest-numbered) LFN entry which appears *first* on disk before `seq - 1 ... 1`, immediately followed by the 8.3 SFN entry.
     - Verify sequence continuity (`N, N-1, ..., 1`), `raw[12] == 0` (type 0), `fat_rd16(raw + 26) == 0`, and **all LFN entries share the same checksum `raw[13]` matching `fat_lfn_checksum(sfn_raw)`** (sum rotates right by 1 each byte over the 11-byte 8.3 name).
     - Extract the 13 UCS-2 code units per LFN entry (offsets `1..10`, `14..25`, `28..31`). Stop at `0x0000`, ignore `0xFFFF` padding; map `0x0020..0x007E` to ASCII (non-ASCII `> 0x7E` mapped to `'_'` or marked unmatchable).
     - If an LFN sequence is malformed, truncated, or its checksum does not match the following SFN entry, discard the orphaned LFN accumulator and fall back to the SFN entry's 8.3 name (resilient to disk corruption).
   - `fat_lookup()` / `fat_scan_dir()` matches against *both* the reconstructed LFN (case-insensitive) and the 8.3 SFN (so existing 8.3 paths like `/disk/SELFTEST.TXT` or `SHORT~1.TXT` both resolve).
   - Record LFN slot range `(lfn_start_sector, lfn_start_slot, lfn_entry_count)` alongside the SFN location inside `FatEntry` so `unlink` deletes the whole LFN+SFN sequence!
3. **Writing & Creating LFN Entries (`write_file`, `mkdir`):**
   - If the requested filename already exists (case-insensitive LFN or SFN match):
     - `write_file`: overwrite existing entry in place (update cluster + size on its SFN entry; LFN entries stay untouched).
     - `mkdir`: fail (already exists).
   - If creating a new entry:
     - Determine if an LFN is needed: if `fat_to_83_exact()` succeeds (fits 8.3 uppercase or valid 8.3 without spaces/mixed-case loss), can write a single SFN entry; if mixed-case or >8.3 or contains spaces/extra dots, generate a valid unique 8.3 basis alias `XXXXXX~N.EXT` (scanning the directory to ensure no SFN collision for `N = 1..999`), compute `checksum = fat_lfn_checksum(sfn_raw)`, and calculate `needed_slots = 1 + (name_len + 12) / 13` (up to 9 slots for 99 chars).
     - Update `fat_find_free_slot()` to `fat_find_free_run(vol, cluster, is_root, needed_slots, ...)` capable of finding `needed_slots` **contiguous** free (`0xE5` or `0x00`) directory slots — extending a cluster-backed directory (FAT32 root or any subdirectory) by allocating a new zeroed cluster if the existing sectors lack a contiguous run! (FAT16 root directory has fixed `root_dir_sectors` and fails cleanly if full.)
     - Write LFN entries in reverse order (`seq = count | 0x40` down to `1`) followed immediately by the SFN entry. If a write fails midway before writing the SFN, roll back any written LFN slots back to `0xE5` and free allocated file clusters.
4. **Deleting (`unlink`):**
   - Mark the SFN entry AND all its associated preceding LFN entries (`lfn_entry_count` slots) with `0xE5`, then free the cluster chain.
5. **Updating Existing Tests & Shell Boundaries:**
   - *[Architect call]* Keep the single-row shell line editor (`max_command_length = 70` in `src/kernel/main.cpp`) and space-splitting `mkfile` parser (`src/kernel/shell.cpp`) unchanged (out of scope for storage hardening).
   - Update `tools/serial-test.sh` lines 118 / 198: instead of asserting `toolongname.txt` fails, test creating/reading/listing/removing a long filename without spaces that fits within 70 command chars (e.g. `/disk/long_file_name_test.txt`) AND test illegal-character rejection via shell (e.g. `/disk/bad*name.txt`).
   - Test filenames containing spaces (`"Long Directory Name"`, `"my long file.txt"`) and `>99`-char length rejection directly via `vfs_write_file()` / `vfs_mkdir()` inside C++ `selftest`.

### Phase 5: Filesystem Consistency (`fat_fsck` + `fsck` shell command)

1. **API & Structures (`src/fs/fat.h` / `src/fs/fat_fsck.cpp` or `fat.cpp`):**
   - Define `FatFsckReport`:
     - `bool clean;`
     - `unsigned int fat_mismatch_count;` (FAT1 != FAT2 entries)
     - `unsigned int out_of_range_entries;` (FAT entry pointing outside `2..cluster_count+1` and not EOC/bad)
     - `unsigned int cycle_count;` (cluster chain loops)
     - `unsigned int cross_link_count;` (two files/dirs claiming the same cluster)
     - `unsigned int size_mismatch_count;` (file byte size vs chain capacity mismatch, or non-zero file with cluster 0 / zero file with non-zero chain)
     - `unsigned int bad_dir_entries;` (invalid `.`/`..` or orphan LFN without matching SFN)
     - `unsigned int orphan_clusters;` (non-zero FAT entries not reachable from any directory entry)
     - `unsigned int repaired_count;`
   - `bool fat_fsck(const char* mount_point, bool repair, FatFsckReport* report);` (*[Architect call]* takes `mount_point`, e.g. `"/disk"`, rather than `volume_index`, so `umount` never shifts targets; shell `fsck` defaults to `"/disk"` when no mount point is given).
2. **Algorithm & Safe-Only Repair Policy (Memory-Bounded):**
   - Acquires `vfs_lock()`.
   - If `repair == true` and the target mount currently has any open `VfsFile` handles (`in_use` with matching `mount_index`), refuse repair and return `false` (`VfsFile` caches `size` and `first_cluster`).
   - Allocates a temporary bitmap/owner array on heap via `kmalloc` (2 bits per cluster = 256 KiB per 1M clusters; for typical <= 64 MiB FAT32 at 1 sector/cluster = ~130k clusters -> ~32 KiB = 8 heap pages, freed with `kfree()` before returning so `FIRST_FREE == LAST_FREE` stays balanced!).
     - Pass 1 (FAT table check): compare FAT1 vs FAT2 (if `fat_count == 2`), count `fat_mismatch_count`; if `repair`, copy FAT1 entry -> FAT2. Also count `out_of_range_entries` (report-only).
     - Pass 2 (Directory tree walk from root): traverse reachable directories using an iterative stack or depth-bounded walk (`FAT_MAX_COMPONENTS`) with cycle detection so corrupt directory loops cannot overflow kernel stack. For each file/dir entry:
       - Walk its cluster chain; detect out-of-range clusters, cycles (within current file or hitting already-visited cluster), and cross-links (cluster already owned by another file). **Cycles, cross-links, out-of-range links, and invalid `.`/`..` entries are report-only** (never blindly mutated, to avoid destroying shared/corrupted user data).
       - Check `file_size`: if `size == 0`, cluster must be `0`; if `size > 0`, `chain_clusters * cluster_bytes >= size` and `(chain_clusters - 1) * cluster_bytes < size`. If `repair == true` and no cycle/cross-link/out-of-range affected this chain, clamp `file_size` down to `chain_clusters * cluster_bytes` (or `0` if cluster is `0`) in its SFN directory entry.
       - Check orphan LFN entries (checksum mismatch or interrupted LFN sequence before `0x00`/`0xE5`/different SFN). If `repair == true` and zero cross-links/cycles were detected, mark orphan LFN slots `0xE5`.
     - Pass 3 (Orphan cluster scan): scan all clusters `2..cluster_count+1`; any cluster whose FAT entry is non-zero (and not marked bad `0xFFF7`/`0x0FFFFFF7`) and wasn't reached in Pass 2 is an **orphan cluster**. If `repair == true` and Pass 2 found **zero** cross-links/cycles/out-of-range entries, set its FAT entry to `0` (free).
3. **Mount Integration & Shell Command:**
   - Shell command `fsck [mount_point] [-r|--repair]` defaults to `"/disk"` and prints the `FatFsckReport` summary clearly.
   - `fat_mount_at()` continues to validate BPB + partition bounds + root directory readability (`fat_validate_bpb()`).
   - `fat_fsck()` and shell `fsck` perform the full 3-pass check (and safe-only repair when `-r`/`--repair` is passed).
   - `selftest` adds corruption-injection test cases on a scratch file/directory/FAT entry:
     - Safe-repair group (orphan cluster, FAT1/FAT2 mismatch, oversized `file_size` beyond chain capacity, orphan LFN): verify `fat_fsck("/disk", false, &rep)` reports them accurately, then `fat_fsck("/disk", true, &rep)` repairs them and a follow-up `fat_fsck("/disk", false, &rep)` returns `clean == true`.
     - Unsafe-structural group (2-cluster cycle / cross-link): verify `fat_fsck("/disk", false, &rep)` detects `cycle_count > 0` (and `fat_fsck("/disk", true, &rep)` does not free clusters or falsely claim clean), then `selftest` explicitly cleans up the injected cycle and verifies `clean == true`.

---

## What's Left to the Builder

- Exact struct/field names for internal cache slots, driver stats, and LFN parser state (as long as public APIs in `block.h`, `fat.h`, `vfs.h` match the contracts above).
- Exact number of read-ahead sectors (recommended: 4 sectors bounded by `max_request` and `device->sectors`) and exact hash/linear scan lookup inside the 128-slot LRU cache (at 128 slots, a linear scan or tiny open-addressed index is ~microseconds).
- Exact `mkfat` CLI flags/layout for the Phase 3 multi-partition test image and Makefile target (`test-multipart`), plus `test-fat16`, `test-gpt`, and `test-ahci` integration.
- Incremental commits/verification checkpoints after each of the 5 phases (each phase must pass `make`, `make test`, `make DISK_MB=16 DISK_FS=fat16 test`, `make test-gpt`, and `make test-ahci` before moving to the next phase).
