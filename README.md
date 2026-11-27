# MyOS (v2.9.1)

A freestanding 32-bit x86 Protected Mode operating system kernel written in C++ and NASM assembly, built for QEMU and MSYS2 UCRT64.

MyOS boots from a custom two-stage 16-bit BIOS bootloader into 32-bit Protected Mode and includes an E820-backed physical memory manager, 2-level paging with recursive mapping, a page-granular kernel heap, a preemptive priority round-robin scheduler, Ring 3 user-mode isolation with `INT 0x80` system calls, PS/2 keyboard & mouse drivers, a COM1 serial console, and a read-only USTAR `initrd` mounted via a Virtual File System (VFS).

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
  - **PMM**: 128 KiB bitmap (`__memory_bitmap_start`, linker-asserted not to overlap the early stack at `0x00088000`) managing 4 KiB physical pages from `0x00200000` upward using BIOS E820 ranges (reserved ranges take precedence).
  - **Paging**: 2-level 32-bit paging with `CR0.PG` and `CR0.WP` enabled. Identity-maps `0..16 MiB` as supervisor-only, maps `16..20 MiB` via a dedicated heap page table, and reserves PDE 1023 (`0xFFC00000` / `0xFFFFF000`) for recursive access. `page_map()` refuses silent overwrites, `page_map_replace()` returns displaced frames, and `page_unmap()` reclaims empty dynamic page tables (`PDE >= 5`).
  - **Kernel Heap**: First-fit page-granular allocator (`kmalloc` / `kfree`) managing the 1023-page virtual window `[0x01000000, 0x013FF000)` with automatic coalescing and pointer/metadata validation.
- **Multitasking, Ring 3 & Syscalls (`src/sched/`, `src/kernel/syscall.cpp`, `src/user/`)**
  - Preemptive priority round-robin scheduler for up to 16 concurrent tasks (`8 KiB` stacks). `PID 0` is the kernel shell; `PID 1` is the permanent low-priority idle task.
  - Per-process Ring 3 page directories with private PDE 0 page tables, read-only mappings for `.usertext` / `.userrodata`, and private zeroed read-write user stacks (`2` pages). User-mode faults terminate only the offending Ring 3 task and reclaim its resources.
  - `INT 0x80` system call ABI (`EAX` = syscall number, `EBX` = argument 1, `EAX` = return value) with per-byte user pointer validation across `0x00010000..0x00FFFFFF`.
- **Initrd & Virtual File System (`src/fs/`, `initrd/`)**
  - `VFS` layer supporting up to 4 mount points and 16 open file handles (`vfs_open`, `vfs_read`, `vfs_close`, `vfs_seek`, `vfs_readdir`, `vfs_stat`).
  - Read-only `USTAR` parser validating `ustar` headers, checksums, octal fields, and rejecting malformed sizes or `..` path traversal.
  - `initrd.tar` packed from `initrd/` at build time and mounted at `/` during boot.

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
│   └── bin/hello
├── tools/
│   └── serial-test.sh         # Headless COM1 TCP automated shell & self-test runner
└── src/
    ├── arch/                  # GDT/TSS, IDT + 8259 PIC, port I/O & CPU/IRQ helpers
    ├── drivers/               # VGA scrollback console, COM1 serial, PS/2 keyboard & mouse, PIT
    ├── fs/                    # USTAR parser, VFS layer, initrd boot verification & mount
    ├── kernel/                # _start entry, shell, INT 0x80 syscall dispatch, selftests
    ├── lib/                   # Freestanding string & argument parsing helpers
    ├── mm/                    # Physical bitmap allocator, 2-level paging, kernel heap
    ├── sched/                 # Preemptive scheduler, kernel & Ring 3 task lifecycle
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
make              # Build boot.bin, stage2.bin, kernel.bin, initrd.tar -> os-image.bin
make run          # Boot os-image.bin in QEMU with a VGA window
make run-serial   # Boot in QEMU with COM1 attached to stdio
make test         # Run both test-boot and test-shell
make test-boot    # Headless boot smoke test verifying serial.log
make test-shell   # Headless COM1 shell, VFS, Ring 3, and selftest suite (tools/serial-test.sh)
make debug        # Run QEMU logging interrupts and CPU resets to qemu.log
make clean        # Remove build/, object/dependency files, binaries, tarballs, and logs
```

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
| | `about`, `ver` | Display OS and kernel version (`MyOS v2.9.1`) |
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
| **Filesystem** | `ls [dir]` | List directory entries in the VFS (defaults to `/`) |
| | `cat <file>` | Print contents of a file from the VFS |
| | `fsinfo` | Display `initrd` boot metadata, VFS mounts, and open handle count |
| **Diagnostics** | `selftest [suite]` | Run built-in kernel self-tests (`all`, `mem`, `sched`, `user`, `input`, `fs`) |

### `selftest` Suites

- `mem`: `PMM`, `HEAP`, `PAGING`
- `sched`: `SCHEDULER`
- `user`: `RING3` (syscall pointer validation + Ring 3 `#PF` fault isolation)
- `input`: `INPUT_IRQ`
- `fs`: `USTAR`, `VFS`, `INITRD`

---

## `INT 0x80` System Calls

| `EAX` | Name | `EBX` Argument | Return (`EAX`) |
| :---: | :--- | :--- | :--- |
| `1` | `putchar` | Character (`char`) | `0` |
| `2` | `print` | Null-terminated user string pointer (max `256` bytes) | `0` on success, `0xFFFFFFFF` on invalid pointer |
| `3` | `getpid` | — | Current task PID |
| `4` | `exit` | — | Does not return (forbidden for `PID <= 1`) |
| `5` | `yield` | — | `0` |
| `6` | `sleep` | Duration in milliseconds (`0..2147483640`) | `0` on success, `0xFFFFFFFF` if invalid or `PID 1` |

---

## Known Limitations

- **Read-only RAM filesystem**: Only the `USTAR` `initrd` is supported; there is no persistent disk driver (ATA/AHCI/NVMe) or writable filesystem yet.
- **Image size bounds**: `initrd.tar` is capped at `983,040` bytes (`0x00110000..0x00200000`), and the kernel plus `.bss` and the 128 KiB PMM bitmap must fit below `0x00088000`.
- **Embedded user programs**: Ring 3 programs reside in `.usertext` / `.userrodata` inside the kernel binary; ELF loading from `initrd` is not yet implemented.
- **Page-granular heap**: `kmalloc()` allocates whole 4 KiB pages within a 1023-page (~4 MiB) virtual window.
- **Static task slots & uniprocessor**: Maximum of 16 concurrent tasks; single-core x86 only (8259 PIC, no APIC/SMP).
- **No FPU/SSE**: Built with `-mno-sse -mno-sse2 -mno-mmx -mno-80387`.
- **Polled serial RX**: COM1 input is drained in the shell idle loop rather than via IRQ4.
