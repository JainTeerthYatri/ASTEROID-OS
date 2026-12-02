CC ?= x86_64-linux-gnu-gcc
LD ?= x86_64-linux-gnu-ld

CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -fno-builtin -m64 -march=x86-64 -mno-red-zone -mcmodel=kernel -mno-mmx -mno-sse -mno-sse2 -Ikernel/limine-protocol/include
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 -T kernel/linker.ld

.PHONY: all clean
all: build/asteroid-kernel.elf

build/main.o: kernel/src/main.c
	mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/asteroid-kernel.elf: build/main.o kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ build/main.o

clean:
	rm -rf build
