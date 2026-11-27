#!/bin/bash
# Headless shell test: boot MyOS, send a command over COM1 and check the reply.
#
# QEMU on Windows does not read a piped stdin for `-serial stdio`, so this
# uses a TCP serial backend plus bash's /dev/tcp client instead.
#
# Usage: bash tools/serial-test.sh [port]

set -u

PORT="${1:-${SERIAL_TEST_PORT:-5599}}"
LOG="serial-shell.log"

rm -f "$LOG"

qemu-system-i386 \
    -drive format=raw,file=os-image.bin \
    -no-reboot -no-shutdown -display none -monitor none \
    -serial "tcp:127.0.0.1:${PORT},server,nowait" \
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

# Give QEMU time to create the listening socket, then open COM1.
sleep 1
if ! exec 3<>"/dev/tcp/127.0.0.1/${PORT}"; then
    echo "TEST FAIL: cannot connect to the COM1 socket on port ${PORT}" >&2
    exit 1
fi

# Let the guest reach the shell prompt before typing.
sleep 2
printf 'help\r' >&3

# Read one byte at a time so nothing is lost when QEMU is killed, and stop
# after 2 seconds of silence.
while IFS= read -r -n 1 -t 2 ch <&3; do
    printf '%s' "$ch" >> "$LOG"
done

exec 3<&-

if grep -q "Available commands:" "$LOG"; then
    echo "TEST PASS: shell accepted a command over COM1"
    exit 0
fi

echo "TEST FAIL: no shell reply over COM1" >&2
cat "$LOG" >&2
exit 1
