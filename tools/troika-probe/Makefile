# Boot probe for the Motorola One Action. make; make image STOCK=../../troika/boot/boot_stock.img; make qemu-test
CC      ?= clang
CC      := clang
LD      := ld.lld
OBJCOPY := llvm-objcopy
FONT     = ../../core/devices/a50/soc/shim
CFLAGS   = --target=aarch64-none-elf -ffreestanding -fno-builtin -nostdlib -fpie -fvisibility=hidden \
           -mgeneral-regs-only -mstrict-align -fno-jump-tables -O2 -Wall -Wextra -I$(FONT)
STOCK   ?= ../../troika/boot/boot_stock.img

all: out/probe.Image

out/%.elf: probe.c start.S probe.ld $(FONT)/font8x8.h
	@mkdir -p out
	$(CC) $(CFLAGS) $(if $(filter qemu,$*),-DQEMU) $(if $(filter min,$*),-DMIN) -c probe.c -o out/$*.o
	$(CC) $(CFLAGS) -c start.S -o out/$*-start.o
	$(LD) -T probe.ld out/$*-start.o out/$*.o -o $@

# .bss as contents, so that the file is image_size long
out/%.Image: out/%.elf
	$(OBJCOPY) --set-section-flags .bss=alloc,load,contents -O binary $< $@

image: out/probe.Image
	python3 pack.py $(STOCK) out/probe.Image out/probe-boot.img

qemu-test: out/qemu.Image
	python3 qemu-test.py out/qemu.Image

clean:
	rm -rf out

.PHONY: all image qemu-test clean
.PRECIOUS: out/%.elf
