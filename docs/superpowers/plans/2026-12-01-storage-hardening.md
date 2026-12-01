# Storage Hardening (v2.9.6) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close five storage-layer correctness gaps from v2.9.5: ATA IRQ blocking, missing FAT mount validation, untested FAT rollback, FAT16-less CI, and `free_page()` releasing reserved memory.

**Architecture:** Each fix is local: an ATA channel lock that yields instead of masking IRQs, a pure BPB/layout validator shared by mount and self-tests, a countdown fault hook in the FAT link writer, a `DISK_FS`-aware test harness plus one CI step, and a 32-entry E820 reserved-range table checked by `free_page()`.

**Tech Stack:** freestanding C++ (i386, `-m32 -march=i386`), NASM, MSYS2 UCRT64 make, QEMU i386, MSYS bash test harness.

**Spec:** `docs/superpowers/specs/2026-12-01-storage-hardening-design.md`

## Global Constraints

- Version after the final task is `v2.9.6`.
- Build: `& 'D:\msys64\usr\bin\bash.exe' -lc 'export PATH=/ucrt64/bin:/usr/bin:$PATH; cd /d/msys64/home/cuong/myos; make -j4'` — zero warnings.
- Full test: `make test` (boot + serial shell/self-test). FAT16: `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`.
- Keep the project's existing style: K&R braces on their own line, 4-space indent, `unsigned int`, no STL/exceptions.
- Do not add LFN, FSInfo, GPT, AHCI, or x86_64 work.
- No new dependency; test-only hooks stay in the existing headers.
- Commit per task; do not push.

## Review Focus

- A successful ATA transfer leaves `EFLAGS.IF` set for the whole command (timer keeps ticking). Owned by Task 1.
- A BPB whose FAT is too small for its cluster count is rejected at mount, not read past the FAT. Owned by Task 2.
- A BPB whose layout arithmetic overflows 32 bits, or whose partition runs past the drive, is rejected. Owned by Task 2.
- A FAT link failure in the middle of a multi-cluster file leaves no orphan clusters and no file entry. Owned by Task 3.
- `free_page()` on an E820-reserved page leaves the free count unchanged. Owned by Task 5.

---

### Task 1: ATA channel lock

**Files:**
- Modify: `src/drivers/ata.h`, `src/drivers/ata.cpp`, `src/kernel/selftest.cpp:1569-1581`

**Interfaces:**
- Consumes: `irq_save()`, `irq_restore()`, `read_eflags()` from `arch/cpu.h`; `task_yield()` from `sched/task.h`.
- Produces: `bool ata_last_transfer_irqs_enabled();` — true when the most recent accepted `ata_transfer()` ran with `EFLAGS.IF` set.

- [ ] **Step 1: Add the failing assertion**

In `test_fat()`, before the existing LBA-bound rejects, do one good read and check the hook:

```cpp
if (!ata_read_sectors(disk_info.drive, 0, 1, probe) ||
    !ata_last_transfer_irqs_enabled())
{
    return false;
}
```

Add `bool ata_last_transfer_irqs_enabled();` to `ata.h` and a stub in `ata.cpp`:

```cpp
bool ata_last_transfer_irqs_enabled()
{
    return false;
}
```

- [ ] **Step 2: Verify it fails**

Run: `make -j4 && make test`
Expected: `[TEST] FAT: FAIL`, then `TEST FAIL: missing FAT write/read self-test`.

- [ ] **Step 3: Implement the channel lock**

In `ata.cpp`:

```cpp
volatile bool ata_channel_locked[2] = { false, false };
bool last_transfer_irqs_enabled = false;

void ata_lock(int bus)
{
    for (;;)
    {
        unsigned int flags = irq_save();
        if (!ata_channel_locked[bus])
        {
            ata_channel_locked[bus] = true;
            irq_restore(flags);
            return;
        }
        irq_restore(flags);
        task_yield();
    }
}

void ata_unlock(int bus)
{
    unsigned int flags = irq_save();
    ata_channel_locked[bus] = false;
    irq_restore(flags);
}
```

In `ata_transfer()`, after the bounds checks and before the first `outb`, replace `unsigned int flags = irq_save();` with:

```cpp
int bus = drive / 2;
ata_lock(bus);
last_transfer_irqs_enabled = (read_eflags() & 0x200) != 0;
```

Replace every `irq_restore(flags);` return path in `ata_transfer()` with `ata_unlock(bus);` (including the early error returns), and add `ata_unlock(bus);` before the final success return. Make the hook return `last_transfer_irqs_enabled`.

- [ ] **Step 4: Verify it passes**

Run: `make -j4 && make test`
Expected: both `TEST PASS` lines, `[TEST] FAT: PASS`.

- [ ] **Step 5: Commit**

```bash
git add src/drivers/ata.h src/drivers/ata.cpp src/kernel/selftest.cpp
git commit -m "fix: keep interrupts enabled during ATA PIO transfers"
```

---

### Task 2: BPB, FAT capacity and partition bounds

**Files:**
- Modify: `src/fs/fat.h`, `src/fs/fat.cpp:1394-1481`, `src/kernel/selftest.cpp:1562-1674`

**Interfaces:**
- Produces: `bool fat_validate_bpb(const unsigned char* sector, unsigned int part_lba, unsigned int part_sectors, unsigned int device_sectors);` — validates a 512-byte FAT boot sector without touching `fat_vol`; returns false on any layout, capacity, or partition-bound violation.

- [ ] **Step 1: Add crafted-BPB cases to `test_fat`**

At the end of `test_fat`, before `return ok;`, add a block with two local helpers (file scope, above `test_fat`):

```cpp
static void st_put16(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void st_put32(unsigned char* p, unsigned int v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static bool test_fat_bpb()
{
    unsigned char s[512];

    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);   // bytes per sector
    s[13] = 1;               // sectors per cluster
    st_put16(s + 14, 32);    // reserved
    s[16] = 2;               // FAT count
    st_put32(s + 32, 131072); // total sectors
    st_put32(s + 36, 1100);  // FAT size
    st_put32(s + 44, 2);     // root cluster

    // Valid FAT32: part ends exactly at the drive end.
    if (!fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;

    // Partition one sector past the drive.
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072 - 1)) return false;

    // FAT too small for cluster_count + 2.
    st_put32(s + 36, 100);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 36, 1100);

    // Layout arithmetic would overflow.
    st_put32(s + 36, 0x80000000U);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 36, 1100);

    // Root cluster outside the data region.
    st_put32(s + 44, 128842);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put32(s + 44, 2);

    // FAT32 with a 16-bit total field set.
    st_put16(s + 19, 1);
    if (fat_validate_bpb(s, 2048, 131072, 2048 + 131072)) return false;
    st_put16(s + 19, 0);

    // Valid FAT16.
    for (int i = 0; i < 512; i++) s[i] = 0;
    s[510] = 0x55;
    s[511] = 0xAA;
    st_put16(s + 11, 512);
    s[13] = 1;
    st_put16(s + 14, 1);
    s[16] = 2;
    st_put16(s + 17, 512);    // root entries
    st_put16(s + 19, 32768);  // total
    st_put16(s + 22, 128);    // FAT size

    if (!fat_validate_bpb(s, 0, 32768, 32768)) return false;

    // FAT16 with a FAT too small for its clusters.
    st_put16(s + 22, 32);
    if (fat_validate_bpb(s, 0, 32768, 32768)) return false;

    return true;
}
```

Call it from `test_fat`: `if (!test_fat_bpb()) ok = false;`

Add a stub in `fat.cpp` so it compiles red:

```cpp
bool fat_validate_bpb(
    const unsigned char* sector,
    unsigned int part_lba,
    unsigned int part_sectors,
    unsigned int device_sectors
)
{
    (void)sector; (void)part_lba; (void)part_sectors; (void)device_sectors;
    return true;
}
```

- [ ] **Step 2: Verify it fails**

Run: `make -j4 && make test`
Expected: `[TEST] FAT: FAIL`.

- [ ] **Step 3: Implement the validator**

In `fat.cpp`, `fat_validate_bpb` parses the same fields as `fat_mount_partition` and applies, in order:

```cpp
// Partition must fit the drive and be non-empty.
if (part_sectors == 0 || part_lba >= device_sectors ||
    part_sectors > device_sectors - part_lba) return false;

// Signature, structural fields (same checks as today), and FAT32/FAT16 fields.
if (sector[510] != 0x55 || sector[511] != 0xAA) return false;
// ... bytes_per_sector == 512, spc power of two 1..64, reserved != 0,
//     fat_count 1..2, fat_size != 0, FAT32 root_cluster >= 2,
//     FAT16 root_entries != 0, FAT32 total16 == 0.

unsigned int total = total16 != 0 ? total16 : total32;
if (total == 0 || total > part_sectors) return false;

// Overflow-safe: fat_count * fat_size, then add reserved + root sectors.
if (fat_size > 0xFFFFFFFFU / fat_count) return false;
unsigned int fat_total = fat_count * fat_size;
if (reserved > total || fat_total > total - reserved) return false;
unsigned int first_data = reserved + fat_total;
if (root_dir_sectors > total - first_data) return false;
first_data += root_dir_sectors;
if (first_data >= total) return false;

unsigned int clusters = (total - first_data) / sectors_per_cluster;
if (clusters < 4085) return false;
if (is_fat32 != (clusters >= 65525)) return false;

unsigned int entries_per_sector = FAT_SECTOR_SIZE / (is_fat32 ? 4 : 2);
unsigned int needed = (clusters + 2 + entries_per_sector - 1) / entries_per_sector;
if (fat_size < needed) return false;

if (is_fat32 && root_cluster >= clusters + 2) return false;
return true;
```

Then make `fat_mount_partition()` call it first:

```cpp
const AtaDriveInfo* info = ata_get_drive(drive);
if (info == 0 || !info->present ||
    !fat_validate_bpb(fat_sector, part_lba, part_sectors, info->size_sectors))
{
    return false;
}
```

and delete the now-duplicated inline checks from `fat_mount_partition` (the fields it still needs for `fat_vol` are re-parsed as today).

- [ ] **Step 4: Verify it passes**

Run: `make -j4 && make test` (FAT32) and `rm -f disk.img && make DISK_MB=16 DISK_FS=fat16 test`, then `rm -f disk.img && make test` to restore the default image.
Expected: `[TEST] FAT: PASS` and both `TEST PASS` lines in both runs.

- [ ] **Step 5: Commit**

```bash
git add src/fs/fat.h src/fs/fat.cpp src/kernel/selftest.cpp
git commit -m "fix: validate FAT BPB, capacity and partition bounds"
```

---

### Task 3: FAT allocation fault injection

**Files:**
- Modify: `src/fs/fat.h`, `src/fs/fat.cpp:145-185`, `src/kernel/selftest.cpp:1562-1674`

**Interfaces:**
- Produces: `void fat_test_fail_write_after(unsigned int writes);` — fail exactly one `fat_fat_set()` after `writes` successful calls, then disable itself so rollback writes succeed; `0xFFFFFFFFU` disables the hook.

- [ ] **Step 1: Add the failing cases**

At the end of `test_fat`, before `return ok;` (after the BPB block):

```cpp
const char* fail_path = "/disk/FAILLINK.BIN";
unsigned char big[600];
for (unsigned int i = 0; i < sizeof(big); i++) big[i] = (unsigned char)('A' + (i % 26));
vfs_unlink(fail_path);

FatDiskInfo embed_before;
if (!fat_get_disk_info(&embed_before)) ok = false;

// Fail the very first FAT write: allocation fails outright.
fat_test_fail_write_after(0);
bool wrote = vfs_write_file(fail_path, big, sizeof(big));
fat_test_fail_write_after(0xFFFFFFFFU);
FatDiskInfo embed_after;
if (!fat_get_disk_info(&embed_after) ||
    wrote || embed_after.free_bytes != embed_before.free_bytes ||
    vfs_stat(fail_path, &stat))
{
    ok = false;
}

// Fail the link write: one cluster is allocated, then rolled back.
fat_test_fail_write_after(1);
wrote = vfs_write_file(fail_path, big, sizeof(big));
fat_test_fail_write_after(0xFFFFFFFFU);
if (!fat_get_disk_info(&embed_after) ||
    wrote || embed_after.free_bytes != embed_before.free_bytes ||
    vfs_stat(fail_path, &stat))
{
    ok = false;
}
```

Add the hook in `fat.h` and a no-op stub in `fat.cpp` returning success (so the test is red):

```cpp
void fat_test_fail_write_after(unsigned int writes)
{
    (void)writes;
}
```

- [ ] **Step 2: Verify it fails**

Run: `make -j4 && make test`
Expected: `[TEST] FAT: FAIL` (both writes incorrectly succeed).

- [ ] **Step 3: Implement the countdown**

In `fat.cpp`, above `fat_fat_set`:

```cpp
unsigned int fat_fail_write_after = 0xFFFFFFFFU;

void fat_test_fail_write_after(unsigned int writes)
{
    fat_fail_write_after = writes;
}
```

At the top of `fat_fat_set()`, after the cluster-valid check:

```cpp
if (fat_fail_write_after != 0xFFFFFFFFU)
{
    if (fat_fail_write_after == 0)
    {
        // One-shot: rollback must be able to write the freed entries.
        fat_fail_write_after = 0xFFFFFFFFU;
        return false;
    }
    fat_fail_write_after--;
}
```

- [ ] **Step 4: Verify it passes**

Run: `make -j4 && make test`
Expected: `[TEST] FAT: PASS`, both `TEST PASS` lines.

- [ ] **Step 5: Commit**

```bash
git add src/fs/fat.h src/fs/fat.cpp src/kernel/selftest.cpp
git commit -m "test: inject FAT allocation failures and verify rollback"
```

---

### Task 4: FAT16 + FAT32 CI

**Files:**
- Modify: `tools/serial-test.sh:10-14,181-182`, `Makefile:197-198`, `.github/workflows/ci.yml`

**Interfaces:**
- Consumes: `fat_get_disk_info().is_fat32` output already printed as `Disk: FAT16|FAT32 mounted at /disk`.

- [ ] **Step 1: Parameterize the serial test**

In `tools/serial-test.sh`, after `LOG=...`:

```bash
DISK_FS="${DISK_FS:-fat32}"
case "$DISK_FS" in
    fat16) DISK_LABEL=FAT16 ;;
    fat32) DISK_LABEL=FAT32 ;;
    *) echo "TEST FAIL: unsupported DISK_FS='$DISK_FS'" >&2; exit 1 ;;
esac
```

Replace the two hardcoded mount checks with:

```bash
check_present "Disk: ${DISK_LABEL} mounted at /disk" "${DISK_LABEL} boot mount"
check_present "${DISK_LABEL} mounted at /disk" "disk command output"
```

- [ ] **Step 2: Export the variable from the Makefile**

Change the `test-shell` recipe to:

```make
	@QEMU="$(QEMU)" DISK_FS="$(DISK_FS)" bash tools/serial-test.sh
```

- [ ] **Step 3: Add the CI step**

In `.github/workflows/ci.yml`, after `Run automated QEMU tests`:

```yaml
      - name: Run FAT16 QEMU tests
        run: |
          rm -f disk.img
          make DISK_MB=16 DISK_FS=fat16 test
```

- [ ] **Step 4: Verify both images locally**

Run, in order:

```bash
rm -f disk.img
make DISK_MB=16 DISK_FS=fat16 test
rm -f disk.img
make test
```

Expected: both runs end with `TEST PASS: shell, memory, scheduler, Ring 3, IPC, and input tests passed`.

- [ ] **Step 5: Commit**

```bash
git add tools/serial-test.sh Makefile .github/workflows/ci.yml
git commit -m "ci: run the QEMU suite on FAT16 and FAT32 images"
```

---

### Task 5: PMM reserved-page ownership

**Files:**
- Modify: `src/mm/pmm.h`, `src/mm/pmm.cpp`, `src/kernel/selftest.cpp:112-145`

**Interfaces:**
- Produces: `bool pmm_page_is_reserved(unsigned int address);` — true when `address` falls inside an E820-reserved range recorded at boot.

- [ ] **Step 1: Add the failing check**

At the end of `test_pmm()`, before `return free_memory_pages == free_before;`:

```cpp
unsigned short count = *(volatile unsigned short*)E820_COUNT_ADDRESS;
E820Entry* entries = (E820Entry*)E820_MAP_ADDRESS;
unsigned int reserved = 0;
for (unsigned int i = 0; i < count && i < 32 && reserved == 0; i++)
{
    if (entries[i].type == 1 || entries[i].base_high != 0 ||
        entries[i].length_low == 0)
    {
        continue;
    }
    unsigned int page = (entries[i].base_low + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    if (page >= MEMORY_START && page >= entries[i].base_low &&
        page - entries[i].base_low < entries[i].length_low)
    {
        reserved = page;
    }
}

if (reserved != 0)
{
    unsigned int free_before_reserved = free_memory_pages;
    if (!pmm_page_is_reserved(reserved))
    {
        return false;
    }
    free_page(reserved);
    if (free_memory_pages != free_before_reserved)
    {
        return false;
    }
}

return free_memory_pages == free_before;
```

Add to `pmm.h` and a stub returning false to `pmm.cpp` so it is red.

- [ ] **Step 2: Verify it fails**

Run: `make -j4 && make test`
Expected: `[TEST] PMM: FAIL`.

- [ ] **Step 3: Record and check the ranges**

In `pmm.cpp`:

```cpp
struct ReservedRange
{
    unsigned int start;
    unsigned int end;
};

ReservedRange reserved_ranges[32];
unsigned int reserved_range_count = 0;
```

In `init_memory_manager()`, reset `reserved_range_count = 0` and, inside the existing reserved-entry loop, record after computing `start`/`end`:

```cpp
if (reserved_range_count < 32 && end > MEMORY_START)
{
    reserved_ranges[reserved_range_count].start =
        start < MEMORY_START ? MEMORY_START : start;
    reserved_ranges[reserved_range_count].end = end;
    reserved_range_count++;
}
```

Implement:

```cpp
bool pmm_page_is_reserved(unsigned int address)
{
    for (unsigned int i = 0; i < reserved_range_count; i++)
    {
        if (address >= reserved_ranges[i].start &&
            address < reserved_ranges[i].end)
        {
            return true;
        }
    }
    return false;
}
```

In `free_page()`, after the alignment and `MAX_MEMORY_PAGES` checks:

```cpp
if (pmm_page_is_reserved(address))
{
    return;
}
```

- [ ] **Step 4: Verify it passes**

Run: `make -j4 && make test`
Expected: `[TEST] PMM: PASS` and both `TEST PASS` lines.

- [ ] **Step 5: Commit**

```bash
git add src/mm/pmm.h src/mm/pmm.cpp src/kernel/selftest.cpp
git commit -m "fix: never free E820-reserved physical pages"
```

---

### Task 6: Remove dead files, bump v2.9.6, docs

**Files:**
- Delete: `tatus --short --untracked-files=all`, `boot.nasm`
- Modify: `src/kernel/config.h`, `src/kernel/main.cpp:79`, `src/kernel/shell.cpp:870,939`, `src/kernel/selftest.cpp:1700`, `tools/serial-test.sh:148,150,179`, `README.md:1,168`, `initrd/readme.txt:1`, `upgrade_plan.md`

**Interfaces:**
- Consumes: nothing new.
- Produces: banner/version `v2.9.6` everywhere the tests check.

- [ ] **Step 1: Delete the stale files**

```bash
git rm "tatus --short --untracked-files=all" boot.nasm
```

- [ ] **Step 2: Bump the version**

Replace every runtime `v2.9.5` with `v2.9.6` in the files listed above (leave historical plan/spec docs at v2.9.5). `initrd/readme.txt` line 1 becomes `MyOS v2.9.6 - Initrd Filesystem`.

- [ ] **Step 3: Update the docs**

- `README.md`: title `# MyOS (v2.9.6)`, version table cell, and a short storage-hardening bullet list (ATA channel lock/yield, BPB+FAT+partition validation, fault-injection test, FAT16+FAT32 CI, E820 reserved-page guard).
- `upgrade_plan.md`: add a `Đã triển khai (v2.9.6):` block with those five items; keep GPT/AHCI/x86_64 under "Còn lại".
- Note the deliberate limitation in README: ATA remains LBA28 PIO; AHCI comes later.

- [ ] **Step 4: Run the full suite**

Run:

```bash
rm -f disk.img
make -j4
make test
rm -f disk.img
make DISK_MB=16 DISK_FS=fat16 test
rm -f disk.img
make test
```

Expected: zero warnings; `MyOS v2.9.6` banner; FAT32 and FAT16 runs both end with `TEST PASS`.
Check `git status --short` is clean (only the intended files changed).

- [ ] **Step 5: Commit**

```bash
git add -A
git commit -m "v2.9.6: storage hardening, docs and cleanup"
```
