CC ?= x86_64-linux-gnu-gcc
LD ?= x86_64-linux-gnu-ld
BUILD_DIR ?= build
EXTRA_CFLAGS ?=

CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pic -fno-pie -fno-builtin -m64 -march=x86-64 -mno-red-zone -mcmodel=kernel -mno-mmx -mno-sse -mno-sse2 -Ikernel/include -Ikernel/limine-protocol/include $(EXTRA_CFLAGS)
ASFLAGS := -ffreestanding -fno-pic -fno-pie -m64 -Ikernel/include
LDFLAGS := -nostdlib -static -z max-page-size=0x1000 -T kernel/linker.ld

.PHONY: all clean
all: $(BUILD_DIR)/asteroid-kernel.elf

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/main.o: kernel/src/main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/framebuffer.o: kernel/mm/framebuffer.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/compositor.o: kernel/mm/compositor.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/graphics_math.o: kernel/mm/graphics_math.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/graphics_pipeline.o: kernel/mm/graphics_pipeline.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/graphics_rasterizer.o: kernel/mm/graphics_rasterizer.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/graphics_scene.o: kernel/mm/graphics_scene.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/descriptors.o: kernel/arch/x86_64/descriptors.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/driver.o: kernel/core/driver.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/pci.o: kernel/core/pci.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/e1000.o: kernel/arch/x86_64/e1000.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/interrupts.o: kernel/arch/x86_64/interrupts.S | $(BUILD_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/pmm.o: kernel/mm/pmm.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/vmm.o: kernel/mm/vmm.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/address_space.o: kernel/mm/address_space.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/heap.o: kernel/mm/heap.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/timer.o: kernel/arch/x86_64/timer.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/keyboard.o: kernel/arch/x86_64/keyboard.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/mouse.o: kernel/arch/x86_64/mouse.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/syscall.o: kernel/core/syscall.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/elf.o: kernel/core/elf.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/vfs_tar.o: kernel/core/vfs_tar.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/ramdisk.o: kernel/mm/ramdisk.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/ata.o: kernel/arch/x86_64/ata.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/persistfs.o: kernel/core/persistfs.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/process.o: kernel/core/process.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/fpu.o: kernel/arch/x86_64/fpu.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/scheduler.o: kernel/core/scheduler.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/context.o: kernel/arch/x86_64/context.S | $(BUILD_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/net_guard.o: kernel/net/net_guard.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/conntrack.o: kernel/net/conntrack.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/arp.o: kernel/net/arp.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/ethernet.o: kernel/net/ethernet.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/firewall.o: kernel/net/firewall.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/icmp.o: kernel/net/icmp.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/ipv4.o: kernel/net/ipv4.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/net.o: kernel/net/net.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/netbuf.o: kernel/net/netbuf.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tcp.o: kernel/net/tcp.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tcp_stack.o: kernel/net/tcp_stack.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/random.o: kernel/crypto/random.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -Ikernel/crypto -c $< -o $@

$(BUILD_DIR)/udp.o: kernel/net/udp.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/asteroid-kernel.elf: $(BUILD_DIR)/main.o $(BUILD_DIR)/framebuffer.o $(BUILD_DIR)/compositor.o $(BUILD_DIR)/graphics_math.o $(BUILD_DIR)/graphics_pipeline.o $(BUILD_DIR)/graphics_rasterizer.o $(BUILD_DIR)/graphics_scene.o $(BUILD_DIR)/descriptors.o $(BUILD_DIR)/driver.o $(BUILD_DIR)/pci.o $(BUILD_DIR)/e1000.o $(BUILD_DIR)/interrupts.o $(BUILD_DIR)/pmm.o $(BUILD_DIR)/vmm.o $(BUILD_DIR)/address_space.o $(BUILD_DIR)/heap.o $(BUILD_DIR)/timer.o $(BUILD_DIR)/keyboard.o $(BUILD_DIR)/mouse.o $(BUILD_DIR)/scheduler.o $(BUILD_DIR)/fpu.o $(BUILD_DIR)/process.o $(BUILD_DIR)/elf.o $(BUILD_DIR)/vfs_tar.o $(BUILD_DIR)/ramdisk.o $(BUILD_DIR)/ata.o $(BUILD_DIR)/persistfs.o $(BUILD_DIR)/syscall.o $(BUILD_DIR)/context.o $(BUILD_DIR)/arp.o $(BUILD_DIR)/ethernet.o $(BUILD_DIR)/firewall.o $(BUILD_DIR)/icmp.o $(BUILD_DIR)/ipv4.o $(BUILD_DIR)/net.o $(BUILD_DIR)/netbuf.o $(BUILD_DIR)/tcp.o $(BUILD_DIR)/tcp_stack.o $(BUILD_DIR)/random.o $(BUILD_DIR)/udp.o $(BUILD_DIR)/conntrack.o $(BUILD_DIR)/net_guard.o kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(BUILD_DIR)/main.o $(BUILD_DIR)/framebuffer.o $(BUILD_DIR)/compositor.o $(BUILD_DIR)/graphics_math.o $(BUILD_DIR)/graphics_pipeline.o $(BUILD_DIR)/graphics_rasterizer.o $(BUILD_DIR)/graphics_scene.o $(BUILD_DIR)/descriptors.o $(BUILD_DIR)/driver.o $(BUILD_DIR)/pci.o $(BUILD_DIR)/e1000.o $(BUILD_DIR)/interrupts.o $(BUILD_DIR)/pmm.o $(BUILD_DIR)/vmm.o $(BUILD_DIR)/address_space.o $(BUILD_DIR)/heap.o $(BUILD_DIR)/timer.o $(BUILD_DIR)/keyboard.o $(BUILD_DIR)/mouse.o $(BUILD_DIR)/scheduler.o $(BUILD_DIR)/fpu.o $(BUILD_DIR)/process.o $(BUILD_DIR)/elf.o $(BUILD_DIR)/vfs_tar.o $(BUILD_DIR)/ramdisk.o $(BUILD_DIR)/ata.o $(BUILD_DIR)/persistfs.o $(BUILD_DIR)/syscall.o $(BUILD_DIR)/context.o $(BUILD_DIR)/arp.o $(BUILD_DIR)/ethernet.o $(BUILD_DIR)/firewall.o $(BUILD_DIR)/icmp.o $(BUILD_DIR)/ipv4.o $(BUILD_DIR)/net.o $(BUILD_DIR)/netbuf.o $(BUILD_DIR)/tcp.o $(BUILD_DIR)/tcp_stack.o $(BUILD_DIR)/random.o $(BUILD_DIR)/udp.o $(BUILD_DIR)/conntrack.o $(BUILD_DIR)/net_guard.o

clean:
	rm -rf build build-divide build-invalid
