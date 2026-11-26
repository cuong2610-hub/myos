CXX = g++
NASM = nasm
LD = ld
OBJCOPY = objcopy
DD = dd
CAT = cat
RM = rm
QEMU = qemu-system-i386

CXXFLAGS = -m32 \
    -ffreestanding \
    -fno-pie \
    -fno-stack-protector \
    -fno-leading-underscore \
    -fno-exceptions \
    -fno-rtti \
    -fno-use-cxa-atexit \
    -fno-builtin \
    -fno-unwind-tables \
    -fno-asynchronous-unwind-tables \
    -ffunction-sections \
    -fdata-sections

LDFLAGS = -m i386pe \
    --image-base 0x0 \
    -T linker.ld \
    --entry=_start

all: os-image.bin

kernel.o: kernel.cpp
	$(CXX) $(CXXFLAGS) -c kernel.cpp -o kernel.o

interrupts.o: interrupts.asm
	$(NASM) -f elf32 interrupts.asm -o interrupts.o

kernel.pe: kernel.o interrupts.o linker.ld
	$(LD) $(LDFLAGS) -o kernel.pe kernel.o interrupts.o

kernel.bin: kernel.pe
	$(OBJCOPY) -O binary kernel.pe kernel.bin
	@SIZE=$$(wc -c < kernel.bin); \
	PAD=$$(( (512 - SIZE % 512) % 512 )); \
	if [ $$PAD -gt 0 ]; then \
		$(DD) if=/dev/zero bs=1 count=$$PAD >> kernel.bin 2>/dev/null; \
	fi

boot.bin: boot.asm kernel.bin
	@bytes=$$(wc -c < kernel.bin); \
	sectors=$$(( (bytes + 511) / 512 )); \
	$(NASM) -f bin -dKERNEL_SECTORS=$$sectors boot.asm -o boot.bin
	@size=$$(wc -c < boot.bin); \
	if [ $$size -ne 512 ]; then \
		echo "ERROR: boot.bin must be exactly 512 bytes, got $$size"; \
		exit 1; \
	fi

os-image.bin: boot.bin kernel.bin
	$(CAT) boot.bin kernel.bin > os-image.bin
	@echo "Kernel binary: $$(wc -c < kernel.bin) bytes"
	@echo "Kernel sectors: $$(( $$(wc -c < kernel.bin) / 512 ))"
	@echo "OS image:      $$(wc -c < os-image.bin) bytes"

run: os-image.bin
	$(QEMU) -drive format=raw,file=os-image.bin -no-reboot -no-shutdown

run-serial: os-image.bin
	$(QEMU) -drive format=raw,file=os-image.bin -no-reboot -no-shutdown -serial stdio

# Headless boot smoke test: QEMU writes the mirrored COM1 console to serial.log.
test: os-image.bin
	@$(RM) -f serial.log
	@timeout -s KILL 8 $(QEMU) -drive format=raw,file=os-image.bin \
		-no-reboot -no-shutdown -display none -monitor none \
		-serial file:serial.log >/dev/null 2>&1 || true
	@grep -q "Kernel started successfully" serial.log \
		&& echo "TEST PASS: kernel booted and reached the shell" \
		|| (echo "TEST FAIL: boot marker missing"; cat serial.log; exit 1)

debug: os-image.bin
	$(QEMU) -drive format=raw,file=os-image.bin -no-reboot -no-shutdown -d int,cpu_reset -D qemu.log

clean:
	$(RM) -f *.bin *.o *.pe *.elf *.log src/*.o src/*/*.o

.PHONY: all run run-serial test debug clean
