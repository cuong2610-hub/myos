MyOS v2.7 - Modular kernel, COM1 debug console, per-process address spaces

Source layout:
  src/arch      GDT/TSS, IDT + PIC, port I/O and CR helpers
  src/drivers   VGA console/scrollback, PS/2 keyboard + mouse, PIT, COM1 serial
  src/mm        physical bitmap allocator, paging, kernel heap
  src/sched     preemptive scheduler, kernel and Ring 3 tasks
  src/kernel    entry point, shell, syscall dispatch
  src/lib       string helpers
  src/user      Ring 3 demo program

Commands:
  help             list commands
  clear, cls       clear the screen
  about, ver       OS / kernel information
  ticks, uptime    timer ticks and time since boot
  mem, alloc       memory information, allocate one page
  heap             kmalloc/kfree test
  paging, map      paging state, page mapping test
  ps               show PID/PPID/state/runs/ticks/priority/mode
  run              create a kernel worker task
  kill N           kill a task by PID
  sleep N          sleep the shell task for N milliseconds
  yield            voluntarily yield the CPU
  mouse            mouse position/buttons/wheel
  usertest         run the Ring 3 syscall demo
  echo <text>      print text

Build and run (MSYS2 UCRT64):
  make             build os-image.bin
  make run         boot in QEMU with the VGA window
  make run-serial  boot with COM1 attached to the terminal
  make test        headless boot test + shell test over COM1
  make clean

Notes:
- COM1 is 115200 8N1. Console output is mirrored to it, and bytes received on
  COM1 are pushed into the keyboard buffer, so the shell is usable headless.
- Each task owns a page directory. Kernel PDEs are shared and propagated to
  every process directory through the recursive mapping at 0xFFC00000, and a
  scratch window at 0x013FF000 maps arbitrary frames for page-table edits.
- Ring 3 code and read-only strings use dedicated user pages; kernel pages are
  supervisor-only and CR0.WP is enabled.
- SSE/MMX/FPU codegen is disabled in the Makefile. CR4.OSFXSR is never set, so
  GCC's `pxor %xmm0` would raise #UD before the IDT exists (triple fault).
- Zero-initialized storage is cleared at boot and omitted from kernel.bin.
