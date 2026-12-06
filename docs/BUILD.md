# Build environment

## Current CI build and boot validation

The GitHub Actions workflow builds the freestanding x86-64 kernel, links the kernel ELF, packages a Limine bootable ISO, and boots it in QEMU. It runs production, divide-error, and invalid-opcode variants and validates serial self-test markers.

The workflow also creates a dedicated 16 MiB raw IDE disk for each variant. It verifies fresh-disk formatting and writes, reboots the same disk, and verifies that the written payload survives reboot. CodeQL analyzes the kernel and user-space test programs.

## Local development

Recommended tools:

- x86_64-linux-gnu GCC and binutils
- GNU Make
- QEMU system x86
- xorriso
- Limine host utility and protocol headers

The CI workflow installs the required tools and pins external GitHub Actions by commit SHA.

## Hardware scope

The current persistent-disk milestone supports a QEMU-compatible primary-master ATA PIO LBA28 disk. It is not yet a general physical-hardware storage driver. Do not point the prototype at a user's real disk. AHCI, NVMe, partition discovery, USB mass storage, and physical-device qualification remain future work.
