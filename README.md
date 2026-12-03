# ASTEROID OS

**MORE POWER. LESS OVERHEAD.**

ASTEROID OS is an independent experimental x86-64 operating system, written in C and x86-64 Assembly. Its long-term goals include a lightweight desktop, gaming support, and AI tools.

## Current status

The project has a bootable kernel prototype. The current main branch includes:

- Limine boot and kernel initialization
- Physical and virtual memory management
- Isolated user processes and a static ELF loader
- A read-only initramfs VFS
- ATA PIO storage with the ASTFS persistent store
- VFS access to persistent files and an initial Ring 3 command shell
- Automated QEMU boot tests and CodeQL analysis

**Not implemented yet:** graphical desktop, production graphics drivers, GPU acceleration, game compatibility layer, and AI platform. These remain future goals; they must not be described as working features.

## Project targets

- Architecture: x86-64
- Kernel languages: C and x86-64 Assembly
- Bootloader: Limine
- Minimum hardware target: 8 GB RAM and 64 GB storage
- Maximum base-installation target: 12 GB
- Development and validation: GCC cross-compiler, NASM, Make, QEMU, and GDB

These are engineering targets, not measured guarantees.

## Repository guide

- `kernel/` — kernel, memory, process, storage, and system code
- `boot/` — boot configuration
- `tests/` — kernel and user-mode tests
- `scripts/` — build and development scripts
- `docs/` — project status, build steps, design notes, and limits
- `.github/workflows/` — automated checks

## Start here

1. Read [Project Status](docs/PROJECT_STATUS.md) for a short progress summary.
2. Read [Build Guide](docs/BUILD.md) to build and test the OS.
3. Read the relevant Stage document before changing a subsystem.

## Safety note

The current ATA driver is a prototype, not a general-purpose physical-disk driver. Do not use it on a disk containing personal data. ASTFS now refuses to format when its reserved sectors are not blank, but safe device selection, explicit format authorization, partition discovery, and hardware qualification are still required before physical-disk use.
