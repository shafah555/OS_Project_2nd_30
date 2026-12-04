# Makefile for kacchiOS
CC = gcc
LD = ld
AS = as

CFLAGS = -m32 -ffreestanding -O2 -Wall -Wextra -nostdinc \
         -fno-builtin -fno-stack-protector -I.
ASFLAGS = --32
LDFLAGS = -m elf_i386

OBJS = boot.o isr.o context_switch.o kernel.o serial.o string.o memory.o interrupts.o process.o scheduler.o

all: kernel.elf

kernel.elf: $(OBJS)
	$(LD) $(LDFLAGS) -T link.ld -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.S
	$(AS) $(ASFLAGS) $< -o $@

run: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none

run-vga: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial mon:stdio

debug: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none -s -S &
	@echo "Waiting for GDB connection on port 1234..."
	@echo "In another terminal run: gdb -ex 'target remote localhost:1234' -ex 'symbol-file kernel.elf'"

clean:
	rm -f *.o kernel.elf tests/*.bin

test:
	gcc -DHOST_TEST -Wall -Wextra -I. tests/test_memory.c tests/test_stubs.c memory.c string.c -o tests/test_memory.bin
	./tests/test_memory.bin
	gcc -DHOST_TEST -Wall -Wextra -I. tests/test_proc_sched.c tests/test_stubs.c process.c scheduler.c memory.c string.c -o tests/test_proc_sched.bin
	./tests/test_proc_sched.bin

.PHONY: all run run-vga debug clean test