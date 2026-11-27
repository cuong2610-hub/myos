MyOS v2.8 - Kernel Stability & Memory Management (32-bit x86 Protected Mode)

1. Architecture overview
------------------------
MyOS is a freestanding 32-bit x86 operating system kernel booted from a
custom 16-bit BIOS bootloader (boot.asm) using INT 13h extensions. The
bootloader enables the A20 line, collects the BIOS E820 memory map at
0x0500/0x0504, switches into 32-bit Protected Mode, and jumps to the
kernel entry point (_start) loaded at physical address 0x00010000.

Key subsystems:
- CPU & Interrupts: Runtime GDT with Ring 0/3 segments and 32-bit TSS,
  remapped 8259 PIC (IRQ0 timer, IRQ1 keyboard, IRQ12 PS/2 mouse), 256-entry
  IDT with normalized exception stubs (vectors 0..31) and INT 0x80 syscall
  gate (DPL 3). Interrupt-safe critical sections use irq_save()/irq_restore()
  which save EFLAGS, execute CLI, and restore the prior IF state.
- Drivers: 80x25 VGA text console with 128-line scrollback buffer, COM1
  serial console (115200 8N1) mirroring output and feeding headless input
  into the synchronized keyboard ring buffer, PS/2 keyboard, PS/2 IntelliMouse
  with wheel support, and 100 Hz PIT timer.
- Memory Management: E820-backed physical bitmap allocator (PMM) starting
  at 2 MiB (0x00200000), 2-level 32-bit paging with CR0.WP enabled,
  recursive page-directory mapping at 0xFFC00000/0xFFFFF000, scratch
  mapping window at 0x013FF000, and a first-fit page-granular kernel heap
  at 0x01000000..0x013FF000.
- Multitasking & Ring 3: Preemptive priority round-robin scheduler (up to
  16 tasks), sleep/wakeup and yield, per-process Ring 3 page directories with
  private user stacks and read-only user code/rodata mappings, and INT 0x80
  system calls with user pointer validation and Ring 3 fault isolation.

2. Source layout
----------------
  boot.asm          16-bit BIOS bootloader (INT 13h, A20, E820, Protected Mode)
  interrupts.asm    32-bit NASM ISR stubs (exceptions, IRQs, INT 0x80)
  linker.ld         Kernel linker script (base 0x00010000, .usertext/.userrodata)
  Makefile          Build, dependency tracking (-MMD -MP), and QEMU test rules
  tools/
    serial-test.sh  Headless COM1 automated shell & self-test runner
  src/
    arch/           GDT/TSS, IDT + PIC, port I/O, CR/EFLAGS/IRQ helpers
    drivers/        VGA console/scrollback, PS/2 keyboard + mouse, PIT, COM1
    mm/             Physical bitmap allocator, paging, first-fit kernel heap
    sched/          Preemptive scheduler, kernel and Ring 3 task lifecycle
    kernel/         Entry point, shell, syscall dispatch, kernel self-tests
    lib/            String and argument parsing helpers
    user/           Embedded Ring 3 demo and Ring 3 self-test programs

3. Build requirements (MSYS2 UCRT64)
------------------------------------
- g++ (MinGW-w64 UCRT64 with -m32 and i386pe ld support)
- nasm
- GNU make, binutils (ld, objcopy), bash, coreutils (dd, cat, rm, grep)
- qemu-system-i386

4. Build, run, and test commands
--------------------------------
  make              Build os-image.bin (automatically tracks header deps)
  make run          Boot os-image.bin in QEMU with VGA window
  make run-serial   Boot in QEMU with COM1 attached to stdio
  make test         Run headless boot smoke test and COM1 shell/self-test suite
  make test-boot    Verify kernel boots and reaches the shell via serial.log
  make test-shell   Run tools/serial-test.sh over COM1 TCP serial
  make debug        Run QEMU with -d int,cpu_reset logged to qemu.log
  make clean        Remove build/, object/dependency files, binaries, and logs

Toolchain variables such as QEMU, CXX, NASM, LD, and OBJCOPY can be
overridden on the make command line (e.g. `make test QEMU=/path/to/qemu`).

5. Shell commands
-----------------
  help             List available commands
  clear, cls       Clear the screen
  about, ver       OS / kernel information
  ticks, uptime    Timer ticks and uptime since boot
  mem, alloc       Memory usage summary, allocate one physical page
  heap             kmalloc/kfree smoke test
  paging, map      Paging state, map/replace test page at 0x40000000
  unmap            Unmap test page at 0x40000000 and free its physical frame
  ps               Show PID/PPID/state/priority/ticks/runs/mode/name
  run              Create a kernel worker task
  kill N           Kill a task by PID (PID 0 and PID 1 are protected)
  sleep N          Sleep the shell task for N milliseconds
  yield            Voluntarily yield the CPU
  mouse            Mouse position, buttons, and wheel state
  usertest         Run the Ring 3 syscall demo
  selftest [suite] Run automated kernel tests (all, mem, sched, user, input)
  echo <text>      Print text

6. Memory management
--------------------
- Physical Memory Manager (src/mm/pmm.cpp): Uses a 128 KiB bitmap placed
  after .bss (verified by linker assertion not to overlap the early stack at
  0x00088000). Manages 4 KiB physical pages from 0x00200000 upward based on
  E820 usable ranges, with reserved E820 ranges taking precedence.
  alloc_page() and free_page() are protected by irq_save()/irq_restore().
- Paging (src/mm/paging.cpp): Identity-maps 0..16 MiB as supervisor-only
  kernel memory, maps 16..20 MiB via a dedicated heap page table, and maps
  PDE 1023 recursively at 0xFFC00000. page_map() refuses to silently overwrite
  an existing mapping to a different physical frame; page_map_replace()
  explicitly returns the displaced frame to the caller. page_unmap()
  reclaims empty dynamically allocated page tables (PDE >= 5).
- Kernel Heap (src/mm/heap.cpp): First-fit page-granular allocator managing
  the 1023-page window [0x01000000, 0x013FF000). Freed virtual address
  ranges coalesce automatically and are reused on subsequent allocations.
  kfree() validates range, page alignment, block head metadata, and ignores
  invalid or double-free pointers.

7. Task management, Ring 3, and syscalls
----------------------------------------
- Tasks (src/sched/task.cpp): Static table of MAX_TASKS = 16 tasks. PID 0 is
  the kernel shell; PID 1 is the permanent low-priority idle task.
  task_create_kernel() and task_create_user() keep tasks in TASK_UNUSED until
  all stacks, contexts, and address spaces are fully initialized. PID
  allocation wraps safely past 0xFFFFFFFF without colliding with active PIDs.
- Ring 3 Isolation: Each user task receives a private page directory and
  private PDE 0 page table with read-only access to .usertext/.userrodata
  and private zeroed read-write stack frames. The shared kernel page
  directory remains supervisor-only. When a Ring 3 task exits or faults,
  its address space and stack frames are released once CR3 switches away.
- Syscalls (INT 0x80, src/kernel/syscall.cpp):
    1: putchar(c)     Print character (VGA + COM1)
    2: print(str)     Print validated null-terminated user string (max 256)
    3: getpid()       Return current task PID
    4: exit()         Terminate current task (forbidden for PID 0 and PID 1)
    5: yield()        Yield CPU to scheduler (returns 0)
    6: sleep(ms)      Sleep for ms milliseconds (returns 0 or -1)
  User pointers are checked for range (0x00010000..0x00FFFFFF), PDE/PTE
  presence, and PAGE_FLAGS_USER permission on every byte before dereference.
  User-mode exceptions terminate only the faulting Ring 3 task; kernel-mode
  exceptions halt the system.

8. Known limitations
--------------------
- No disk driver or filesystem is implemented; user programs must be
  embedded in the kernel image (.usertext / .userrodata sections).
- Kernel heap allocations are page-granular (minimum 4 KiB per allocation)
  within a 1023-page (~4 MiB) virtual window.
- Maximum of 16 concurrent task slots with statically sized kernel/user
  stack virtual regions in .bss.
- Single-core uniprocessor only (no APIC/SMP support).
- FPU/MMX/SSE codegen is disabled in the Makefile (-mno-sse -mno-80387).
- COM1 serial input is polled in the shell idle loop rather than IRQ4-driven.
