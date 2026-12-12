# MyOS (v3.0.0)

A freestanding 32-bit x86 Protected Mode operating system kernel written in C++ and NASM assembly, built for QEMU and MSYS2 UCRT64.

MyOS boots from a custom two-stage 16-bit BIOS bootloader into 32-bit Protected Mode and includes an E820-backed physical memory manager, 2-level paging with recursive mapping, a page-granular kernel heap, a preemptive priority scheduler with time slices and aging, Ring 3 user-mode isolation with `INT 0x80` system calls, an ELF32 executable loader that runs standalone programs from `/bin`, process and thread management, blocking I/O, pipes and named message queues, futex-style synchronization, cooperative signals, a named system service registry, PS/2 keyboard & mouse drivers, a COM1 serial console, and a read-only USTAR `initrd` mounted via a Virtual File System (VFS).

---

## Features

- **Two-Stage BIOS Bootloader (`boot.asm`, `stage2.asm`)**
  - Stage 1 MBR (`0x7C00`) verifies `INT 13h` extensions and loads Stage 2 (`0x7E00`).
  - Stage 2 validates kernel bounds, loads `kernel.bin` to `0x00010000`, enables the A20 line (fast A20 `0x92` + keyboard controller fallback), queries the BIOS `INT 15h E820` memory map (`0x0500` / `0x0504`), copies `initrd.tar` above 1 MiB (`0x00110000`) via Unreal Mode and a low bounce buffer (`0x00009000`), writes `InitrdBootInfo` at `0x00000900`, and switches into 32-bit Protected Mode.
- **CPU, Interrupts & Critical Sections (`src/arch/`)**
  - Runtime GDT with Ring 0 / Ring 3 code and data segments plus a 32-bit TSS.
  - Remapped 8259 PIC (`IRQ0` PIT timer, `IRQ1` PS/2 keyboard, `IRQ12` PS/2 mouse).
  - 256-entry IDT with normalized CPU exception stubs (`0..31`) and `INT 0x80` syscall gate (`DPL 3`).
  - Interrupt-safe critical sections via `irq_save()` / `irq_restore()`.
- **Drivers & Console (`src/drivers/`)**
  - 80x25 VGA text console (`0x000B8000`) with a 128-line scrollback buffer and mouse-wheel scrolling.
  - COM1 serial console (`115200 8N1`) mirroring VGA output and feeding polled serial input into the keyboard ring buffer (256 entries) for headless usage.
  - PS/2 keyboard (arrow-key cursor editing and 16-entry command history) and PS/2 IntelliMouse with wheel support.
  - 100 Hz PIT system timer (`IRQ0`).
- **Memory Management (`src/mm/`)**
  - **PMM**: 128 KiB bitmap (`__memory_bitmap_start`, linker-asserted not to overlap the early stack at `0x00088000`) managing 4 KiB physical pages from `0x00200000` upward using BIOS E820 ranges (reserved ranges take precedence). Up to 32 E820-reserved ranges are recorded at boot, and `free_page()` refuses them so firmware memory cannot be handed out again.
  - **Paging**: 2-level 32-bit paging with `CR0.PG` and `CR0.WP` enabled. Identity-maps `0..16 MiB` as supervisor-only, maps `16..20 MiB` via a dedicated heap page table, and reserves PDE 1023 (`0xFFC00000` / `0xFFFFF000`) for recursive access. `page_map()` refuses silent overwrites, `page_map_replace()` returns displaced frames, and `page_unmap()` reclaims empty dynamic page tables (`PDE >= 5`).
  - **Kernel Heap**: First-fit page-granular allocator (`kmalloc` / `kfree`) managing the 1023-page virtual window `[0x01000000, 0x013FF000)` with automatic coalescing and pointer/metadata validation.
- **Multitasking, Ring 3 & Syscalls (`src/sched/`, `src/kernel/syscall.cpp`, `src/user/`, `userland/`)**
  - Preemptive priority scheduler for up to 16 concurrent tasks (`8 KiB` kernel stacks) with per-task time slices: a quantum of 3 ticks plus the task priority, and longest-ready-first ordering among equal priorities so recently unblocked tasks cannot starve longer waiters. `PID 0` is the kernel shell; `PID 1` is the permanent low-priority idle task.
  - Processes own an `AddressSpace`, a refcounted `FileTable`, and a shared `SignalState` (private `CR3` and signal state per process). Threads share their process address space, PID group (`tgid`), file descriptors, and signal state.
  - **User memory isolation**: the kernel page directory is cloned for every process, but the user window `0x02000000..0x03FFFFFF` is backed by private page tables. User stacks live at `0x03F00000..0x04000000`; kernel mappings stay supervisor-only.
  - **ELF32 loader** (`src/fs/elf.cpp`): validates the ELF header and program headers, loads `PT_LOAD` segments into the private address space, applies segment flags, and rejects truncated or malformed images.
  - **Standalone userland** (`userland/`): programs are compiled and linked as position-absolute PE images at `0x02000000`, flattened with `objcopy -O binary`, and wrapped into ELF32 `ET_EXEC` by `tools/elfwrap.cpp`. `make` stages them into `build/initrd/bin/` and packs them into `initrd.tar`.
  - `INT 0x80` system call ABI (`EAX` = number, `EBX`/`ECX`/`EDX` = arguments, `EAX` = result) with per-page user pointer validation across the current process's page tables. Blocking calls return a private restart code (`0xFFFFFFFE`) which the userlib wrappers retry transparently, keeping state transitions atomic and timeout-aware.
  - Process exit, fault isolation, and resource reclamation: dead tasks release file descriptors, thread references, wait-queue entries, service registrations, futexes, signal state, and private page tables; resources are destroyed only after the last reference and once their `CR3` is no longer loaded.
- **IPC, Synchronization & System Services (`src/ipc/`, `src/kernel/signal.cpp`, `src/kernel/service.cpp`)**
  - **Wait queues**: generic blocking primitive used by keyboard reads, pipes, message queues, futexes, and signal waits. Tasks enter `TASK_BLOCKED`/`TASK_SLEEPING` and are woken by `wait_queue_wake_one`/`n`/`all`.
  - **Pipes** (`src/ipc/pipe.cpp`): anonymous byte streams created with `pipe()`; reader/writer ends are file descriptors with blocking read/write, EOF detection, and writer/reader wakeups.
  - **Named message queues** (`src/ipc/mqueue.cpp`): global queues openable by name from unrelated processes, with whole-message copies (up to 64 bytes), blocking send/receive, and reference-counted lifetime.
  - **Futures/futexes** (`src/ipc/futex.cpp`): address-keyed wait queues attached to a process's signal state for user-space synchronization, with optional timeouts and wake(`count`) support.
  - **Signals** (`src/kernel/signal.cpp`): process-wide pending/blocked masks with cooperative `sigwait()` delivery. Fatal signals terminate a process unless a thread explicitly registered interest; `SIGCHLD` notifies a parent on child exit.
  - **Service registry** (`src/kernel/service.cpp`): named services mapping a name to a PID and message-queue ID. Services are removed automatically when their process exits. `/bin/ipcserver` and `/bin/ipcclient` demonstrate cross-process discovery, notification, and request/reply.
- **Initrd & Virtual File System (`src/fs/`, `initrd/`)**
  - `VFS` layer supporting up to 4 mount points and 16 open file handles (`vfs_open`, `vfs_read`, `vfs_close`, `vfs_seek`, `vfs_readdir`, `vfs_stat`, `vfs_write_file`, `vfs_unlink`, `vfs_mkdir`).
  - Read-only `USTAR` parser validating `ustar` headers, checksums, octal fields, and rejecting malformed sizes or `..` path traversal.
  - `initrd.tar` packed from `initrd/` at build time and mounted at `/` during boot.
- **Storage (`src/drivers/block.cpp`, `ata.cpp`, `ahci.cpp`, `src/fs/partition.cpp`, `gpt.cpp`, `mbr.cpp`, `fat.cpp`)**
  - Block layer with 64-bit LBA, bounds-checked read/write, and request splitting into backend-sized transfers. Devices are named `ata0..ata3` and `ahci0..ahci3`.
  - ATA PIO driver (LBA28) for primary/secondary master and slave, with `IDENTIFY`, LBA bounds checks, 512-byte sector read/write, `FLUSH CACHE` on writes, and a per-channel lock that yields instead of masking interrupts during the transfer.
  - AHCI driver: legacy PCI probe for class `01/06/01`, ABAR mapped at `0xFC000000` with `PCD`, port stop/start, `IDENTIFY DEVICE`, and 48-bit `READ/WRITE DMA EXT` plus `FLUSH CACHE EXT`. DMA buffers live in two PMM pages mapped at `0xFB000000`.
  - Partition layer reads LBA 0 and selects GPT when a protective MBR (`0xEE`) is present, otherwise the four MBR primary entries.
  - GPT parser validates the primary header signature, revision, reserved field, CRC32, current/backup LBA relationship, usable range, entry-array CRC32 and location, partition bounds, and partition overlap. It reads metadata only; it does not repair partitions or validate the backup header contents. Microsoft Basic Data and EFI System partitions are marked as FAT.
  - MBR primary partition parser (`0x01`/`0x04`/`0x06`/`0x0E` FAT16 and `0x0B`/`0x0C` FAT32 types).
  - Read/write FAT16/FAT32 driver chosen by BPB and cluster count: FAT chain allocation/free, fixed and subdirectory traversal, 8.3 names, file create/truncate/delete, and `mkdir`.
  - Mount validates the BPB, the FAT capacity for the cluster count, and the partition bounds against the device before touching data.
  - `fat_test_fail_write_after()` injects one FAT write failure so the self-test can prove allocation rollback leaves no orphan clusters.
  - The first FAT16/FAT32 partition on any block device (MBR or GPT) is mounted at `/disk`.
  - `tools/mkfat.cpp` builds MBR or GPT images (`fat16`, `fat32`, `gpt`); `make test-gpt` and `make test-ahci` exercise the new paths.
  - Known limits: FAT arithmetic and ATA remain 32-bit/LBA28; AHCI requires LBA48 and moves one sector per command. FAT mounts only the first usable FAT partition at `/disk`, supports 8.3 names only, and has no volume consistency checker.

---

## Memory Map

| Physical / Virtual Range | Purpose |
| :--- | :--- |
| `0x00000500` – `0x00000504` | BIOS E820 entry count and 24-byte descriptor table |
| `0x00000900` | `InitrdBootInfo` handoff struct (`magic = 0x494E5244`, version `1`) |
| `0x00007C00` | Stage 1 MBR bootloader (`boot.bin`, 512 bytes) |
| `0x00007E00` | Stage 2 bootloader (`stage2.bin`, 4 sectors) |
| `0x00009000` | Stage 2 sector bounce buffer for copying `initrd` above 1 MiB |
| `0x00010000` – `< 0x00088000` | Kernel (`.text`, `.usertext`, `.userrodata`, `.rodata`, `.data`, `.bss`) + 128 KiB PMM bitmap |
| `0x00090000` | Early Protected Mode stack top (`ESP`) |
| `0x000B8000` | 80x25 VGA text-mode framebuffer |
| `0x00100000` – `0x00105FFF` | Kernel page directory (`0x00100000`), initial page tables `0..3`, and heap page table |
| `0x00110000` – `0x001FFFFF` | `initrd.tar` USTAR image in RAM (`INITRD_MAX_SIZE` = `983,040` bytes) |
| `0x00200000+` | PMM-managed physical RAM (`MEMORY_START`) |
| `0x01000000` – `0x013FEFFF` | Kernel heap virtual window (`1,023` pages) |
| `0x013FF000` | Scratch page mapping window (`PAGE_TABLE_SCRATCH`) |
| `0x02000000` – `0x03FFFFFF` | Per-process user program window (private PDE 8..15) |
| `0x03F00000` – `0x03FFFFFF` | Per-process user stack (8 pages, top at `0x04000000`) |
| `0xFB000000` – `0xFB001FFF` | AHCI DMA memory (two PMM pages: command lists, FIS, command table, sector buffer) |
| `0xFC000000` – `0xFC002FFF` | AHCI MMIO window (ABAR, `PCD`) |
| `0xFFC00000` – `0xFFFFFFFF` | Recursive page-table mapping (`0xFFFFF000` = page directory) |

---

## Project Structure

```text
.
├── .github/workflows/ci.yml   # GitHub Actions CI (MSYS2 UCRT64 build + QEMU tests)
├── boot.asm                   # Stage 1 MBR bootloader (INT 13h -> Stage 2)
├── stage2.asm                 # Stage 2 bootloader (A20, E820, initrd load, Protected Mode)
├── interrupts.asm             # 32-bit NASM ISR stubs (exceptions 0..31, IRQs, INT 0x80)
├── linker.ld                  # Kernel linker script (base 0x00010000, .usertext/.userrodata)
├── Makefile                   # Build rules, -MMD/-MP deps, initrd packing, QEMU targets
├── initrd/                    # Files packed into initrd.tar (USTAR) and mounted at /
│   ├── hello.txt
│   ├── readme.txt
│   └── bin/                   # Staged ELF32 executables (hello, thread, fault,
│                              #   ipcserver, ipcclient)
├── userland/                  # Standalone Ring 3 programs + CRT/linker script
│   ├── crt0.asm
│   ├── user.ld
│   ├── userlib.h / userlib.cpp
│   ├── hello.cpp
│   ├── thread.cpp
│   ├── fault.cpp
│   ├── ipcserver.cpp
│   └── ipcclient.cpp
├── tools/
│   ├── elfwrap.cpp            # Flat binary -> ELF32 ET_EXEC wrapper
│   ├── mkfat.cpp              # MBR + FAT16/FAT32 disk image builder
│   └── serial-test.sh         # Headless COM1 TCP automated shell & self-test runner
└── src/
    ├── arch/                  # GDT/TSS, IDT + 8259 PIC, port I/O & CPU/IRQ helpers
    ├── drivers/               # VGA console, COM1, PS/2 keyboard & mouse, PIT, ATA PIO
    ├── fs/                    # USTAR, VFS, ELF32 loader, initrd, MBR, FAT16/FAT32, fdtable
    ├── ipc/                   # Wait queues, pipes, message queues, futexes
    ├── kernel/                # _start entry, shell, console, syscall dispatch,
│                              #   signals, service registry, selftests
    ├── lib/                   # Freestanding string & argument parsing helpers
    ├── mm/                    # PMM, paging, kernel heap, user address spaces
    ├── sched/                 # Priority scheduler, processes, threads, lifecycle
    └── user/                  # Embedded Ring 3 demo & Ring 3 self-test programs
```

---

## Prerequisites (MSYS2 UCRT64)

On Windows with **MSYS2 UCRT64** (matching `.github/workflows/ci.yml`):

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-gcc \
  mingw-w64-ucrt-x86_64-binutils \
  mingw-w64-ucrt-x86_64-qemu \
  nasm \
  make
```

Standard Unix utilities (`bash`, `tar`, `dd`, `cat`, `rm`, `grep`, `timeout`) are also used by `Makefile` and `tools/serial-test.sh`.

---

## Build, Run & Test

```bash
make              # Build userland ELFs, boot/stage2/kernel, initrd.tar, disk.img -> os-image.bin
make run          # Boot os-image.bin in QEMU with a VGA window
make run-serial   # Boot in QEMU with COM1 attached to stdio
make test         # Run both test-boot and test-shell
make test-boot    # Headless boot smoke test verifying serial.log
make test-shell   # Headless COM1 shell, VFS, ATA/FAT16/FAT32, Ring 3, and selftest suite
make test-gpt     # Same suite against a GPT + FAT32 image on IDE
make test-ahci    # Same suite with the data disk behind an ICH9 AHCI controller
make debug        # Run QEMU logging interrupts and CPU resets to qemu.log
make clean        # Remove build/, object/dependency files, binaries, tarballs, disk.img, and logs
```

`make` also generates `disk.img` (64 MiB MBR + FAT32) and every QEMU target attaches it as the primary IDE slave. Override with `make DISK_MB=32 DISK_FS=fat32`; FAT32 needs at least ~34 MiB. `make DISK_MB=16 DISK_FS=fat16` still produces the old FAT16 image (8–512 MiB); `DISK_FS=gpt` produces a GPT + FAT32 image. Delete `disk.img` first or the existing image is reused. CI runs the full QEMU suite on the default FAT32 image, a 16 MiB FAT16 image, a GPT image, and an AHCI disk.

Toolchain variables (`CXX`, `NASM`, `LD`, `OBJCOPY`, `TAR`, `QEMU`, `QEMU_FLAGS`) can be overridden on the `make` command line, for example:

```bash
make test QEMU=/path/to/qemu-system-i386
```

---

## Shell Commands

| Category | Command | Description |
| :--- | :--- | :--- |
| **General** | `help` | List available commands |
| | `clear`, `cls` | Clear the VGA screen |
| | `about`, `ver` | Display OS and kernel version (`MyOS v3.0.0`) |
| | `ticks`, `uptime` | Show PIT tick count (`100 Hz`) and uptime in seconds |
| | `mouse` | Show PS/2 mouse presence, coordinates, wheel, and buttons |
| | `echo <text>` | Print text to the console |
| **Memory** | `mem` | Show managed RAM, used pages, and free physical pages |
| | `alloc` | Allocate one 4 KiB physical page via PMM |
| | `heap` | Run a `kmalloc(100)` / `kfree()` smoke test |
| | `paging` | Display `CR0` paging status and `CR3` address |
| | `map`, `unmap` | Map or unmap a test page at virtual `0x40000000` |
| **Tasks & Ring 3** | `ps` | Show task table (`PID`, `PPID`, `STATE`, `PRI`, `TICKS`, `RUNS`, `MODE`, `NAME`) |
| | `run` | Spawn a kernel worker task |
| | `kill <pid>` | Terminate a task by PID (`PID 0` and running/dead tasks are protected) |
| | `sleep <ms>` | Sleep the shell task for `<ms>` milliseconds |
| | `yield` | Voluntarily yield the CPU to the scheduler |
| | `usertest` | Launch the embedded Ring 3 syscall demo (`user_program`) |
| | `exec <path>` | Load an ELF32 program from the VFS, run it in Ring 3, and wait for exit |
| | `spawn <path>` | Load and run an ELF32 program in the background (use `wait <pid>` to reap) |
| | `wait <pid>` | Wait for a PID to exit and print its exit status |
| **Filesystem** | `ls [dir]` | List directory entries in the VFS (defaults to `/`) |
| | `cat <file>` | Print contents of a file from the VFS |
| | `fsinfo` | Display `initrd` boot metadata, VFS mounts, and open handle count |
| | `disk` | Show block devices, partition table (MBR/GPT), FAT16/FAT32 mount, partition LBA, cluster size, and free space |
| | `mkfile <path> [text]` | Create or overwrite a file (write support is the FAT `/disk` mount) |
| | `mkdir <path>` | Create a directory on the FAT `/disk` mount |
| | `rm <path>` | Remove a FAT file or empty directory |
| **Diagnostics** | `selftest [suite]` | Run built-in kernel self-tests (`all`, `mem`, `sched`, `user`, `elf`, `input`, `fs`, `ipc`) |

### `selftest` Suites

- `mem`: `PMM`, `HEAP`, `PAGING`
- `sched`: `SCHEDULER`
- `user`: `RING3` (syscall pointer validation + Ring 3 `#PF` fault isolation)
- `elf`: `ELF` (loader validation, execution, and fault cleanup) and `THREAD` (shared address-space threads)
- `input`: `INPUT_IRQ`
- `fs`: `USTAR`, `VFS`, `INITRD`, and `FAT` (write/read/stat/mkdir/delete round-trip when a disk is attached)
- `ipc`: `PIPE`, `MQUEUE`, `FUTEX`, `SIGNAL`, `SERVICE`, `PROCINFO`

---

## `INT 0x80` System Calls

| `EAX` | Name | Arguments (`EBX`, `ECX`, `EDX`) | Return (`EAX`) |
| :---: | :--- | :--- | :--- |
| `1` | `putchar` | `char` | `0` |
| `2` | `print` | Null-terminated user string pointer (max `256` bytes) | `0` on success, `0xFFFFFFFF` on invalid pointer |
| `3` | `getpid` | — | Current process PID |
| `4` | `exit` | Exit code | Does not return (forbidden for `PID 0`/`1`) |
| `5` | `yield` | — | `0` |
| `6` | `sleep` | Duration in milliseconds (`0..2147483640`) | `0` on success, `0xFFFFFFFF` if invalid or `PID 1` |
| `7` | `getppid` | — | Parent PID |
| `8` | `gettid` | — | Current thread ID (PID) |
| `9` | `write` | `fd`, buffer, count (`fd` 1 or 2) | Bytes written, `0xFFFFFFFF` on error |
| `10` | `read` | `fd`, buffer, count (`fd` 0 = keyboard, `>= 3` = VFS) | Bytes read, `0xFFFFFFFF` on error |
| `11` | `brk` | New break address (`0` = query) | Current break, `0xFFFFFFFF` on failure |
| `12` | `open` | Path, flags | File descriptor (`>= 3`), `0xFFFFFFFF` on error |
| `13` | `close` | File descriptor | `0`, `0xFFFFFFFF` on error |
| `14` | `lseek` | File descriptor, offset | New offset, `0xFFFFFFFF` on error |
| `15` | `thread_create` | Entry address, user stack top | New thread PID, `0` on error |
| `16` | `ticks` | — | Current PIT tick count |
| `17` | `pipe` | `int fds[2]` (out) | `0` on success, `0xFFFFFFFF` on error |
| `18` | `mq_open` | Name | Message-queue fd (`>= 3`), `0xFFFFFFFF` on error |
| `19` | `mq_close` | Message-queue fd | `0`, `0xFFFFFFFF` on error |
| `20` | `mq_send` | fd, data, size (`<= 64`) | Bytes sent, `0xFFFFFFFF` on error |
| `21` | `mq_recv` | fd, buffer, size | Bytes received, `0xFFFFFFFF` on error |
| `22` | `futex_wait` | Address, expected value, timeout ms (`0xFFFFFFFF` = infinite) | `0` on wake/timeout, `0xFFFFFFFF` on error |
| `23` | `futex_wake` | Address, count | Number of waiters woken |
| `24` | `sigsend` | Target PID/TGID, signal number | `0` on success, `0xFFFFFFFF` on error |
| `25` | `sigwait` | Signal bit set, timeout ms, `unsigned int*` out | Signal number, `0` on timeout, `0xFFFFFFFF` on error |
| `26` | `sigprocmask` | Blocked signal mask | Previous mask |
| `27` | `sigpending` | — | Pending signal mask |
| `28` | `service_register` | Name, message-queue fd | `0` on success, `0xFFFFFFFF` on error |
| `29` | `service_lookup` | Name, `unsigned int*` PID out, `unsigned int*` queue out | `1` found, `0` not found, `0xFFFFFFFF` on error |
| `30` | `service_unregister` | Name | `0` on success, `0xFFFFFFFF` on error |
| `31` | `process_info` | PID, `ProcessInfo*` out | `0` on success, `0xFFFFFFFF` on error |
| `32` | `set_priority` | PID, priority (`0..3`) | `0` on success, `0xFFFFFFFF` on error |

Blocking calls (`read`, `mq_send`, `mq_recv`, `futex_wait`, `sigwait`) may return `0xFFFFFFFE` internally; the `userlib` wrappers automatically re-issue the syscall so user programs never observe it. Message queues are shared by name, so independent Ring 3 processes can rendezvous without inherited descriptors.

---

## Known Limitations

- **Static ELF32 userland**: Programs are single-segment `ET_EXEC` images linked at `0x02000000` with no dynamic linker, shared libraries, or `elf_i386` runtime support. Userland is built as a PE image and wrapped into ELF32 at build time.
- **Two filesystems, one writable**: `/` is a read-only in-RAM `USTAR` initrd; `/disk` is a writable FAT16/FAT32 partition on the QEMU ATA disk. AHCI, GPT, and hot-plug are not implemented yet, and FAT names are limited to 8.3 (no LFN).
- **Image size bounds**: `initrd.tar` is capped at `983,040` bytes (`0x00110000..0x00200000`), and the kernel plus `.bss` and the 128 KiB PMM bitmap must fit below `0x00088000`.
- **Page-granular heap**: `kmalloc()` allocates whole 4 KiB pages within a 1023-page (~4 MiB) virtual window.
- **Static task slots & uniprocessor**: Maximum of 16 concurrent tasks; single-core x86 only (8259 PIC, no APIC/SMP).
- **No FPU/SSE**: Built with `-mno-sse -mno-sse2 -mno-mmx -mno-80387`.
- **Polled serial RX**: COM1 input is drained in the shell idle loop rather than via IRQ4.
- **Cooperative signals**: Signals are consumed explicitly with `sigwait()`; there are no user-installed handlers or automatic context switches into signal code. Fatal signals terminate a process unless a thread registered interest.
- **Restartable blocking I/O**: A blocking syscall that already made partial progress returns that partial count instead of restarting, so callers that need an exact byte count should retry.
