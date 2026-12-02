# ASTEROID OS

**MORE POWER. LESS OVERHEAD.**

ASTEROID OS is an experimental x86-64 operating system project focused on a lightweight gaming and AI-oriented experience, with Intel UHD-class integrated graphics as an initial optimization target.

> This repository is at the early kernel-foundation stage. Gaming, desktop, GPU acceleration, and AI capabilities are long-term goals, not implemented features yet.

## Project principles

- Build an independent kernel; ASTEROID OS is not intended to be a Linux distribution.
- Keep the core small and modular.
- Prioritize measurable performance and low background overhead.
- Develop and test incrementally in virtual machines before attempting physical hardware.
- Design the ASTEROID desktop around the approved purple/electric-blue visual identity.

## Initial target

- Architecture: x86-64
- Kernel languages: C and x86-64 Assembly
- Boot protocol: Limine (bootloader; not the kernel)
- Development tools: GCC cross-compiler, NASM, Make, QEMU, and GDB
- Initial validation: compile freestanding kernel objects in GitHub Actions

## Repository layout

- boot/: bootloader configuration and boot notes
- kernel/: kernel entry point and core source
- scripts/: build and development helpers
- docs/: architecture and roadmap notes
- .github/workflows/: automated checks

## Current status

The repository contains the initial source layout and a compile-only CI check. It does not yet produce a bootable ISO. Boot protocol integration, memory management, interrupts, drivers, scheduling, userspace, graphics, gaming, and AI support will be added in staged milestones.

## Build

See docs/BUILD.md for the current cross-compilation setup and limitations.
