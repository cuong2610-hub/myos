MyOS v2.6 - Protected Ring 3 and Process/Task Manager

This version keeps the working v2.2 boot/input/Ring3 foundation and upgrades
multitasking bookkeeping and task control:

Commands:
  ps       show PID/PPID/state/runs/CPU ticks/priority/mode
  run      create a kernel worker task
  kill N   kill a task by PID
  ticks    timer counter
  uptime   time since boot
  mem      memory information
  heap     heap allocator test
  mouse    mouse state
  usertest Ring 3 syscall demo

Notes:
- Preemptive scheduler/context switching remains the existing working design.
- Ring 3 code and read-only strings use dedicated user pages; kernel pages are
  supervisor-only and CR0.WP is enabled. Tasks still share one address space.
- Zero-initialized storage is cleared at boot and omitted from kernel.bin.
- Build in MSYS2 UCRT64 with: make clean && make && make run
