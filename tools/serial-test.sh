#!/bin/bash
# Headless shell & kernel self-test: boot MyOS, drive the shell over COM1,
# and verify commands, memory consistency, scheduler, Ring 3, IPC, and self-tests.
#
# QEMU on Windows does not read a piped stdin for `-serial stdio`, so this
# uses a TCP serial backend plus bash's /dev/tcp client instead.
#
# Usage: bash tools/serial-test.sh [port]

set -u

PORT="${1:-${SERIAL_TEST_PORT:-5599}}"
QEMU_BIN="${QEMU:-qemu-system-i386}"
LOG="serial-shell.log"

DISK_FS="${DISK_FS:-fat32}"
EXPECT_GPT=0
case "$DISK_FS" in
    fat16) DISK_LABEL=FAT16 ;;
    fat32) DISK_LABEL=FAT32 ;;
    gpt) DISK_LABEL=FAT32; EXPECT_GPT=1 ;;
    *) echo "TEST FAIL: unsupported DISK_FS='$DISK_FS'" >&2; exit 1 ;;
esac

QEMU_MACHINE="${QEMU_MACHINE:-}"
DISK_ARGS="${DISK_ARGS:--drive format=raw,file=disk.img,if=ide,index=1}"

rm -f "$LOG"

"$QEMU_BIN" $QEMU_MACHINE \
    -drive format=raw,file=os-image.bin \
    $DISK_ARGS \
    -no-reboot -no-shutdown -display none -monitor none \
    -serial "tcp:127.0.0.1:${PORT},server" \
    >/dev/null 2>&1 &
QPID=$!

cleanup()
{
    kill "$QPID" 2>/dev/null
    sleep 0.2
    kill -9 "$QPID" 2>/dev/null
    wait "$QPID" 2>/dev/null
}
trap cleanup EXIT

# Poll until QEMU opens the TCP serial socket (up to 6 seconds).
# execfail keeps a refused connection from killing the script, and the
# redirect must stay on its own: putting 2>/dev/null on the exec line makes
# MSYS bash exit on a refused connect instead of returning to the loop.
shopt -s execfail
sleep 0.5
CONNECTED=0
for _ in $(seq 1 30); do
    if ! kill -0 "$QPID" 2>/dev/null; then
        echo "TEST FAIL: QEMU exited before opening COM1 socket on port ${PORT}" >&2
        exit 1
    fi
    if exec 3<>"/dev/tcp/127.0.0.1/${PORT}"; then
        CONNECTED=1
        break
    fi
    sleep 0.2
done

if [ "$CONNECTED" -ne 1 ]; then
    echo "TEST FAIL: cannot connect to the COM1 socket on port ${PORT}" >&2
    exit 1
fi

read_until_quiet()
{
    local timeout_s="${1:-2}"
    while IFS= read -r -N 1 -t "$timeout_s" ch <&3; do
        printf '%s' "$ch" >> "$LOG"
    done
}

send_cmd()
{
    local cmd="$1"
    local wait_s="${2:-1}"
    printf '%s\r' "$cmd" >&3
    read_until_quiet "$wait_s"
}

# Wait for initial boot banner and shell prompt.
read_until_quiet 2

send_cmd "help" 1
send_cmd "about" 1
send_cmd "ver" 1
send_cmd "mem" 1
send_cmd "heap" 1
send_cmd "map" 1
send_cmd "map" 1
send_cmd "unmap" 1
send_cmd "ps" 1
send_cmd "run" 1
send_cmd "kill 0" 1
send_cmd "kill 1" 1
send_cmd "kill 5" 1
send_cmd "sleep 30" 1
send_cmd "yield" 1
send_cmd "echo hello_myos_v28" 1
send_cmd "fsinfo" 1
send_cmd "ls" 1
send_cmd "ls /bin" 1
send_cmd "cat hello.txt" 1
send_cmd "cat readme.txt" 1
send_cmd "cat /missing.txt" 1
send_cmd "disk" 1
send_cmd "ls /disk" 1
send_cmd "mkfile /disk/note.txt hello_fat16" 1
send_cmd "cat /disk/note.txt" 1
send_cmd "rm /disk/note.txt" 1
send_cmd "cat /disk/note.txt" 1
send_cmd "mkfile /disk/toolongname.txt x" 1
send_cmd "disk" 1
send_cmd "mkfile /disk/second.txt two" 1
send_cmd "cat /disk/second.txt" 1
send_cmd "rm /disk/second.txt" 1
send_cmd "mkdir /disk/TMPDIR" 1
send_cmd "ls /disk/TMPDIR" 1
send_cmd "rm /disk/TMPDIR" 1
send_cmd "usertest" 2
send_cmd "exec /bin/hello" 3
send_cmd "exec /bin/thread" 3
send_cmd "exec /bin/fault" 3
send_cmd "spawn /bin/ipcserver" 1
send_cmd "exec /bin/ipcclient" 3
send_cmd "selftest all" 8
send_cmd "selftest ipc" 8
send_cmd "mem" 1

exec 3<&-

check_present()
{
    local pattern="$1"
    local label="$2"
    if ! grep -q "$pattern" "$LOG"; then
        echo "TEST FAIL: missing ${label} ('${pattern}')" >&2
        cat "$LOG" >&2
        exit 1
    fi
}

check_absent()
{
    local pattern="$1"
    local label="$2"
    if grep -q "$pattern" "$LOG"; then
        echo "TEST FAIL: unexpected ${label} ('${pattern}')" >&2
        cat "$LOG" >&2
        exit 1
    fi
}

check_present "MyOS v3.0.0" "boot banner"
check_present "Available commands:" "help output"
check_present "MyOS kernel v3.0.0" "ver output"
check_present "kfree: OK" "heap command output"
check_present "Mapped virtual 0x40000000" "map command output"
check_present "Unmapped 0x40000000" "unmap command output"
check_present "1   0   READY" "idle task PID 1 in ps"
check_present "Started worker PID 5" "run command output"
check_present "PID 0 is the kernel shell" "kill 0 protection"
check_present "Task is missing, already dead, or currently running." "kill 1 protection"
check_present "Killed PID 5" "kill 5 command output"
check_present "hello_myos_v28" "echo command output"
check_present "Hello from Ring 3 user mode!" "usertest Ring 3 output"
check_present "Ring 3 task resumed." "usertest Ring 3 sleep/resume output"
check_present "\[TEST\] PMM: PASS" "PMM self-test"
check_present "\[TEST\] HEAP: PASS" "Heap self-test"
check_present "\[TEST\] PAGING: PASS" "Paging self-test"
check_present "\[TEST\] SCHEDULER: PASS" "Scheduler self-test"
check_present "\[TEST\] RING3: PASS" "Ring 3 self-test"
check_present "\[TEST\] ELF: PASS" "ELF loader self-test"
check_present "\[TEST\] THREAD: PASS" "Thread self-test"
check_present "\[TEST\] INPUT_IRQ: PASS" "Input & IRQ self-test"
check_present "\[TEST\] USTAR: PASS" "USTAR parser self-test"
check_present "\[TEST\] GPT: PASS" "GPT malformed-metadata self-test"
check_present "\[TEST\] VFS: PASS" "VFS self-test"
check_present "\[TEST\] INITRD: PASS" "Initrd bounds self-test"
check_present "Initrd USTAR mounted at /" "initrd boot mount message"
check_present "Initrd status : MOUNTED" "fsinfo mounted status"
check_present "/ -> ustar" "fsinfo VFS root mount"
check_present "hello.txt" "ls hello.txt output"
check_present "readme.txt" "ls readme.txt output"
check_present "Hello from MyOS initrd filesystem!" "cat hello.txt output"
check_present "MyOS v3.0.0 - Initrd Filesystem" "cat readme.txt output"
check_present "cat: '/missing.txt': file not found" "missing file error output"
check_present "Disk: ${DISK_LABEL} mounted at /disk" "${DISK_LABEL} boot mount"
check_present "${DISK_LABEL} mounted at /disk" "disk command output"
if [ "$EXPECT_GPT" -eq 1 ]; then
    check_present "Disk: FAT32 mounted at /disk (GPT" "GPT boot mount"
fi
check_present "mkfile: '/disk/toolongname.txt': write failed" "long 8.3 name rejected"
check_present "Wrote 11 bytes to /disk/note.txt" "mkfile command output"
check_present "Wrote 3 bytes to /disk/second.txt" "second mkfile after rm"
check_present "Created directory /disk/TMPDIR" "mkdir command output"
check_present "Removed /disk/TMPDIR" "rm directory command output"
check_present "Removed /disk/note.txt" "rm command output"
check_present "cat: '/disk/note.txt': file not found" "rm removed the file"
check_present "\[TEST\] FAT: PASS" "FAT write/read self-test"
check_present "Hello from /bin/hello (ELF32 Ring 3)!" "exec /bin/hello output"
check_present "\[exit 0\]" "exec /bin/hello exit status"
check_present "THREAD_OK" "exec /bin/thread output"
check_present "ELF_FAULT_START" "exec /bin/fault output"
check_present "R3_SYSCALL_OK" "Ring 3 syscall validation"
check_present "R3_FAULT_START" "Ring 3 fault test start"
check_present "User task terminated." "Ring 3 fault isolation"
check_present "IPC_SERVER_READY" "IPC service registration"
check_present "IPC_CLIENT_REPLY=ECHO:PING" "cross-process IPC echo reply"
check_present "IPC_CLIENT_SERVER_STATE=" "process info syscall"
check_present "\[TEST\] PIPE: PASS" "pipe IPC self-test"
check_present "\[TEST\] MQUEUE: PASS" "message queue self-test"
check_present "\[TEST\] FUTEX: PASS" "futex synchronization self-test"
check_present "\[TEST\] SIGNAL: PASS" "signal self-test"
check_present "\[TEST\] SERVICE: PASS" "service registry self-test"
check_present "\[TEST\] PROCINFO: PASS" "process info self-test"
check_present "SELFTEST_ALL_PASS" "overall self-test pass marker"

check_absent "R3_SYSCALL_FAIL" "Ring 3 syscall validation failure"
check_absent "R3_FAULT_SURVIVED" "Ring 3 escaped kernel protection"
check_absent "SELFTEST_FAIL" "self-test failure"
check_absent "System halted." "kernel panic"

# Verify free page count before and after map/unmap + selftest all is identical.
FIRST_FREE=$(tr -d '\r' < "$LOG" | grep "^Free pages  :" | head -n 1 | awk '{print $4}')
LAST_FREE=$(tr -d '\r' < "$LOG" | grep "^Free pages  :" | tail -n 1 | awk '{print $4}')
if [ -z "$FIRST_FREE" ] || [ "$FIRST_FREE" != "$LAST_FREE" ]; then
    echo "TEST FAIL: memory leak detected (Free pages before=${FIRST_FREE}, after=${LAST_FREE})" >&2
    cat "$LOG" >&2
    exit 1
fi

echo "TEST PASS: shell, memory, scheduler, Ring 3, IPC, and input tests passed (free pages=${LAST_FREE})"
exit 0
