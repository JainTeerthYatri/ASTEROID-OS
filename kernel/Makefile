CC ?= x86_64-elf-gcc
AS ?= nasm
CFLAGS := -std=c11 -ffreestanding -fno-stack-protector -fno-pic -m64 -mno-red-zone -Wall -Wextra -Werror -O2 -Ikernel/include
ASFLAGS := -f elf64

C_SOURCES := kernel/src/main.c
ASM_SOURCES := kernel/arch/x86_64/boot.S
OBJECTS := $(C_SOURCES:.c=.o) $(ASM_SOURCES:.S=.o)

.PHONY: all clean
all: build/asteroid-kernel-objects.ok

build/asteroid-kernel-objects.ok: $(OBJECTS)
	@mkdir -p build
	@touch $@

kernel/src/%.o: kernel/src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

kernel/arch/x86_64/%.o: kernel/arch/x86_64/%.S
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf build $(OBJECTS)
