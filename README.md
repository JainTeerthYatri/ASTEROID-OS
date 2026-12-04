# ASTEROID OS

**MORE POWER. LESS OVERHEAD.**

ASTEROID OS is an independent experimental x86-64 operating system, written in C and x86-64 Assembly. Its long-term goals include a lightweight desktop, gaming support, and AI tools.

## Current project status

**Current development branch:** `management-asteroid-os`  
**Current stage:** Stage 4A — Display Foundation, implemented and integrated.  
**Next active milestone:** Stage 4B — 3D Graphics Foundation, owner-approved; implementation is pending/in progress only when code work begins.

The current repository contains a bootable kernel prototype with:

- Limine boot and kernel initialization
- Physical and virtual memory management
- Isolated user processes, static ELF loading, and an initial Ring 3 runtime
- Read-only initramfs VFS and persistent ASTFS storage through a prototype ATA PIO driver
- Initial Ring 3 serial-console shell
- Validated Limine RGB framebuffer driver with 24-bit and 32-bit pixel output, clipping, and framebuffer self-tests
- Automated QEMU boot/storage/framebuffer checks and CodeQL workflow

Stage 4A framebuffer foundation is integrated on the management branch. Stage 4B's scope and acceptance criteria are documented, but its 3D math, camera, software triangle/depth renderer, and deterministic 3D scene are **not implemented yet**.

**Not implemented yet:** graphical desktop/window manager, the approved final boot and desktop designs as functioning interfaces, production graphics drivers, GPU acceleration, game compatibility layer, and AI platform. These remain future goals; do not describe them as working features.

## Project targets

- Architecture: x86-64
- Kernel languages: C and x86-64 Assembly
- Bootloader: Limine
- Minimum hardware target: 8 GB RAM and 64 GB storage
- Maximum base-installation target: 12 GB

These are engineering targets, not measured guarantees.

## Repository guide

- `kernel/` — kernel, memory, process, storage, and display foundation
- `boot/` — boot configuration
- `tests/` — kernel and user-mode tests
- `docs/` — project status, roadmap, build steps, and stage specifications
- `.github/workflows/` — automated checks

## Development workflow

- Ongoing work and integration happen directly on `management-asteroid-os`.
- `main` is the stable/release branch and must not be changed without explicit owner approval.
- `backup-asteroid-os` is a protected historical backup and must remain untouched.
- Do not create stage-specific branches or PRs unless the owner explicitly changes this workflow.

## Start here

1. Read [Project Status](docs/PROJECT_STATUS.md) for the verified current state.
2. Read [Roadmap](docs/ROADMAP.md) for stage completion.
3. Read [Build Guide](docs/BUILD.md) to build and test the OS.
4. Read the relevant Stage document before changing a subsystem.

## Safety note

The current ATA driver is a prototype, not a general-purpose physical-disk driver. Do not use it on a disk containing personal data. ASTFS has guardrails, but safe device selection, explicit format authorization, partition discovery, and hardware qualification are still required before physical-disk use.
