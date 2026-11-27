CXX ?= g++
NASM ?= nasm
LD ?= ld
OBJCOPY ?= objcopy
DD ?= dd
CAT ?= cat
RM ?= rm
QEMU ?= qemu-system-i386
QEMU_FLAGS ?= -no-reboot -no-shutdown

# -march=i386 + -mno-sse/-mno-mmx/-mno-80387 keep GCC from emitting FPU/SSE
# instructions. CR4.OSFXSR is never set, so any SSE op faults (#UD) long
# before the IDT exists -> triple fault.
CXXFLAGS = -m32 \
    -march=i386 \
    -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
    -O2 \
    -Wall -Wextra \
    -MMD -MP \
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
    -fno-strict-aliasing \
    -ffunction-sections \
    -fdata-sections \
    -Isrc

LDFLAGS = -m i386pe \
    --image-base 0x0 \
    -T linker.ld \
    --entry=_start

SRCS = $(wildcard src/*.cpp) $(wildcard src/*/*.cpp)
OBJS = $(patsubst src/%.cpp,build/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)

all: os-image.bin

build/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@

interrupts.o: interrupts.asm
	$(NASM) -f elf32 interrupts.asm -o interrupts.o

kernel.pe: $(OBJS) interrupts.o linker.ld
	$(LD) $(LDFLAGS) -o kernel.pe $(OBJS) interrupts.o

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
	$(QEMU) -drive format=raw,file=os-image.bin $(QEMU_FLAGS)

run-serial: os-image.bin
	$(QEMU) -drive format=raw,file=os-image.bin $(QEMU_FLAGS) -serial stdio

# Headless boot smoke test: QEMU writes the mirrored COM1 console to serial.log.
test: test-boot test-shell

test-boot: os-image.bin
	@$(RM) -f serial.log
	@timeout -s KILL 8 $(QEMU) -drive format=raw,file=os-image.bin \
		$(QEMU_FLAGS) -display none -monitor none \
		-serial file:serial.log >/dev/null 2>&1 || true
	@grep -q "Kernel started successfully" serial.log \
		&& echo "TEST PASS: kernel booted and reached the shell" \
		|| (echo "TEST FAIL: boot marker missing"; cat serial.log; exit 1)

# Headless shell test: type a command into COM1 and check the reply.
test-shell: os-image.bin
	@QEMU="$(QEMU)" bash tools/serial-test.sh

debug: os-image.bin
	$(QEMU) -drive format=raw,file=os-image.bin $(QEMU_FLAGS) -d int,cpu_reset -D qemu.log

clean:
	$(RM) -rf build
	$(RM) -f *.bin *.o *.pe *.elf *.log *.d

-include $(DEPS)

.PHONY: all run run-serial test test-boot test-shell debug clean
