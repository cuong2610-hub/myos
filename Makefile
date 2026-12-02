CXX ?= g++
NASM ?= nasm
LD ?= ld
OBJCOPY ?= objcopy
DD ?= dd
CAT ?= cat
RM ?= rm
TAR ?= tar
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

STAGE2_SECTORS = 4
INITRD_DIR = initrd
INITRD_STAGE = build/initrd
INITRD_MAX_BYTES = 983040

DISK_IMG = disk.img
DISK_MB ?= 64
DISK_FS ?= fat32
DISK_DRIVE = -drive format=raw,file=$(DISK_IMG),if=ide,index=1
MKDISK = build/tools/mkfat.exe

USER_BASE = 0x02000000
USER_PROGRAMS = hello thread fault ipcserver ipcclient
USERLAND_CXXFLAGS = $(CXXFLAGS) -Iuserland
USERLAND_PES = $(addprefix build/userland/,$(addsuffix .pe,$(USER_PROGRAMS)))
USERLAND_ELFS = $(addprefix build/userland/,$(addsuffix .elf,$(USER_PROGRAMS)))
ELFWRAP = build/tools/elfwrap.exe

SRCS = $(wildcard src/*.cpp) $(wildcard src/*/*.cpp)
OBJS = $(patsubst src/%.cpp,build/%.o,$(SRCS))
DEPS = $(OBJS:.o=.d)
INITRD_DEPS = $(shell find $(INITRD_DIR) 2>/dev/null)

all: os-image.bin $(DISK_IMG)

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

build/userland/crt0.o: userland/crt0.asm
	@mkdir -p $(@D)
	$(NASM) -f win32 $< -o $@

build/userland/%.o: userland/%.cpp userland/userlib.h
	@mkdir -p $(@D)
	$(CXX) $(USERLAND_CXXFLAGS) -c $< -o $@

build/userland/%.pe: build/userland/crt0.o build/userland/%.o build/userland/userlib.o userland/user.ld
	$(LD) -m i386pe --image-base $(USER_BASE) -T userland/user.ld \
		--entry=_start -o $@ \
		build/userland/crt0.o build/userland/$*.o build/userland/userlib.o

build/userland/%.bin: build/userland/%.pe
	$(OBJCOPY) -O binary $< $@

$(ELFWRAP): tools/elfwrap.cpp
	@mkdir -p $(@D)
	$(CXX) -O2 -std=c++17 $< -o $@

$(MKDISK): tools/mkfat.cpp
	@mkdir -p $(@D)
	$(CXX) -O2 -std=c++17 $< -o $@

$(DISK_IMG): $(MKDISK)
	$(MKDISK) $@ $(DISK_MB) $(DISK_FS)

build/userland/%.elf: build/userland/%.bin $(ELFWRAP)
	@entry=$$(nm build/userland/$*.pe | awk '$$3 == "_start" { print $$1 }'); \
	memsz=$$(nm build/userland/$*.pe | awk '$$3 == "__image_end" { print $$1 }'); \
	if [ -z "$$entry" ] || [ -z "$$memsz" ]; then \
		echo "ERROR: missing _start/__image_end in $*.pe"; \
		exit 1; \
	fi; \
	entry=$$(( $(USER_BASE) + 0x$$entry )); \
	memsz=$$(( 0x$$memsz )); \
	$(ELFWRAP) $< $@ $(USER_BASE) $$entry $$memsz

initrd.tar: $(INITRD_DEPS) $(USERLAND_ELFS)
	@$(RM) -rf $(INITRD_STAGE)
	@mkdir -p $(INITRD_STAGE)/bin
	@cp -r $(INITRD_DIR)/. $(INITRD_STAGE)/
	@for program in $(USER_PROGRAMS); do \
		cp build/userland/$$program.elf $(INITRD_STAGE)/bin/$$program; \
	done
	$(TAR) --format=ustar --sort=name --owner=0 --group=0 --numeric-owner \
		-C $(INITRD_STAGE) -cf $@ .
	@ibytes=$$(wc -c < $@); \
	if [ $$ibytes -gt $(INITRD_MAX_BYTES) ]; then \
		echo "ERROR: $@ ($$ibytes bytes) exceeds INITRD_MAX_SIZE ($(INITRD_MAX_BYTES) bytes)"; \
		$(RM) -f $@; \
		exit 1; \
	fi

boot.bin: boot.asm
	$(NASM) -f bin -dSTAGE2_SECTORS=$(STAGE2_SECTORS) boot.asm -o boot.bin
	@size=$$(wc -c < boot.bin); \
	if [ $$size -ne 512 ]; then \
		echo "ERROR: boot.bin must be exactly 512 bytes, got $$size"; \
		exit 1; \
	fi

stage2.bin: stage2.asm kernel.bin initrd.tar
	@kbytes=$$(wc -c < kernel.bin); \
	ksectors=$$(( (kbytes + 511) / 512 )); \
	ibytes=$$(wc -c < initrd.tar); \
	isectors=$$(( (ibytes + 511) / 512 )); \
	klba=$$(( 1 + $(STAGE2_SECTORS) )); \
	ilba=$$(( klba + ksectors )); \
	$(NASM) -f bin \
		-dKERNEL_LBA=$$klba \
		-dKERNEL_SECTORS=$$ksectors \
		-dINITRD_LBA=$$ilba \
		-dINITRD_SECTORS=$$isectors \
		-dINITRD_SIZE=$$ibytes \
		stage2.asm -o stage2.bin
	@size=$$(wc -c < stage2.bin); \
	max_bytes=$$(( $(STAGE2_SECTORS) * 512 )); \
	if [ $$size -gt $$max_bytes ]; then \
		echo "ERROR: stage2.bin ($$size bytes) exceeds $$max_bytes bytes"; \
		exit 1; \
	fi; \
	pad=$$(( max_bytes - size )); \
	if [ $$pad -gt 0 ]; then \
		$(DD) if=/dev/zero bs=1 count=$$pad >> stage2.bin 2>/dev/null; \
	fi

os-image.bin: boot.bin stage2.bin kernel.bin initrd.tar
	$(CAT) boot.bin stage2.bin kernel.bin initrd.tar > os-image.bin
	@echo "Stage2 binary: $$(wc -c < stage2.bin) bytes ($(STAGE2_SECTORS) sectors)"
	@echo "Kernel binary: $$(wc -c < kernel.bin) bytes ($$(( $$(wc -c < kernel.bin) / 512 )) sectors)"
	@echo "Initrd archive: $$(wc -c < initrd.tar) bytes ($$(( $$(wc -c < initrd.tar) / 512 )) sectors)"
	@echo "OS image:      $$(wc -c < os-image.bin) bytes"

run: os-image.bin $(DISK_IMG)
	$(QEMU) -drive format=raw,file=os-image.bin $(DISK_DRIVE) $(QEMU_FLAGS)

run-serial: os-image.bin $(DISK_IMG)
	$(QEMU) -drive format=raw,file=os-image.bin $(DISK_DRIVE) $(QEMU_FLAGS) -serial stdio

# Headless boot smoke test: QEMU writes the mirrored COM1 console to serial.log.
test: test-boot test-shell

test-boot: os-image.bin $(DISK_IMG)
	@$(RM) -f serial.log
	@timeout -s KILL 8 $(QEMU) -drive format=raw,file=os-image.bin $(DISK_DRIVE) \
		$(QEMU_FLAGS) -display none -monitor none \
		-serial file:serial.log >/dev/null 2>&1 || true
	@grep -q "Kernel started successfully" serial.log \
		&& echo "TEST PASS: kernel booted and reached the shell" \
		|| (echo "TEST FAIL: boot marker missing"; cat serial.log; exit 1)

# Headless shell test: type a command into COM1 and check the reply.
test-shell: os-image.bin $(DISK_IMG)
	@QEMU="$(QEMU)" DISK_FS="$(DISK_FS)" bash tools/serial-test.sh

# GPT image on the default IDE controller.
test-gpt: os-image.bin
	@$(RM) -f $(DISK_IMG)
	@$(MAKE) --no-print-directory DISK_FS=gpt $(DISK_IMG)
	@QEMU="$(QEMU)" DISK_FS=gpt bash tools/serial-test.sh

# AHCI: OS image stays on IDE, the data disk is on an added ICH9 controller.
test-ahci: os-image.bin
	@$(RM) -f $(DISK_IMG)
	@$(MAKE) --no-print-directory DISK_FS=fat32 $(DISK_IMG)
	@QEMU="$(QEMU)" DISK_FS=fat32 \
		DISK_ARGS="-device ich9-ahci,id=ahci -drive id=disk,format=raw,file=$(DISK_IMG),if=none -device ide-hd,drive=disk,bus=ahci.1" \
		bash tools/serial-test.sh

debug: os-image.bin $(DISK_IMG)
	$(QEMU) -drive format=raw,file=os-image.bin $(DISK_DRIVE) $(QEMU_FLAGS) -d int,cpu_reset -D qemu.log

clean:
	$(RM) -rf build
	$(RM) -f *.bin *.o *.pe *.elf *.log *.d *.tar disk.img

-include $(DEPS)

.PHONY: all run run-serial test test-boot test-shell test-gpt test-ahci debug clean
