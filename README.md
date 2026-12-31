# ORBITRON OS

**MORE POWER. LESS OVERHEAD.**

ORBITRON OS is an experimental x86-64 operating system written in C and x86-64 Assembly.

## Verified project position

**Development branch:** `management-ORBITRON-OS`  
**Current milestone:** Stage 4F.9.7 — independent TLS interoperability and security qualification. Stage 4F.9.1–4F.9.6 have passed their documented QEMU integration gates; 4F.9.7 has passed independent GnuTLS TLS 1.3 interoperability and bounded sanitizer/mutation checks. Production trust, entropy, fuzzing, performance, key-erasure and external review remain open; see the Project Status and Roadmap.

The repository includes a Limine-bootable kernel, physical and virtual memory management, interrupt/exception handling, a timer-driven scheduler, isolated Ring 3 processes, syscall dispatch, ELF64 loading, an initramfs VFS, prototype persistent storage, and a Ring 3 serial-console shell.

Stage 4 includes:
- **4A:** validated Limine RGB framebuffer output (24/32-bit), clipped drawing primitives, and framebuffer self-tests.
- **4B:** fixed-point graphics math, camera/projection/clipping, bounded software triangle rasterization, depth buffering, and a deterministic software-rendered scene.
- **4C:** bounded alpha-composited surfaces, layer ordering, damage tracking, keyboard focus, pointer routing, and a PS/2 mouse input foundation.

Stage 4E adds a bounded kernel driver registry with resource claims and lifecycle management, PCI discovery/BAR validation, managed legacy devices, and a polling QEMU Intel E1000 driver with DMA transmit/receive operations. Stage 4F reuses that NIC for a default-deny Ethernet/IPv4 firewall, ARP/IPv4 delivery, ICMP Echo, UDP endpoints and process-owned UDP sockets, plus a deliberately bounded TCP socket profile. Host-side tests use AddressSanitizer and UndefinedBehaviorSanitizer where configured; the QEMU pipeline includes a live E1000 ARP and UDP DNS request/response check. CodeQL analysis runs separately in GitHub Actions.

## Explicitly not implemented

This is **not** a complete consumer desktop OS. It does not yet provide a live graphical desktop/window manager/dock, hardware GPU acceleration, broad physical-hardware driver qualification, game compatibility/runtime, or the AI platform. Networking remains experimental and QEMU-focused: no general routing, DHCP, IPv6, broad NIC support, full standards-complete TCP, TLS, or post-quantum secure transport is claimed. USB, audio, and GPU driver families are not implemented. Physical hardware qualification has not been established.

The ATA PIO LBA28 driver and ASTFS are prototypes validated against a QEMU virtual disk. Do not use them on disks containing personal data. Safe physical-device identification, partition discovery, explicit format authorization, and hardware qualification are prerequisites for real-disk support.

## Project targets

- Architecture: x86-64
- Kernel languages: C and x86-64 Assembly
- Bootloader: Limine
- Minimum hardware target: 8 GB RAM and 64 GB storage
- Maximum base-installation target: 12 GB

These are engineering targets, not measured guarantees or current benchmarks.

## Compatibility note\n\nThe public product name is ORBITRON OS. Existing `asteroid`-prefixed source paths, C symbols, test names and serial markers are retained as internal compatibility identifiers; they are not the product branding.\n\n## Repository guide

- `kernel/` — kernel, memory, process, storage, display, graphics, and input foundations
- `boot/` — boot configuration
- `rootfs/` — initial user-space files
- `tests/` — host-side and user-mode tests
- `docs/` — roadmap, status, build instructions, and stage specifications
- `.github/workflows/` — automated build, QEMU, and CodeQL checks

## Development workflow

- Ongoing integration occurs on `management-ORBITRON-OS`.
- `main` is the stable branch; promote only after stage-wide verification and review.
- `backup-ORBITRON-OS` is the stable backup and should be synchronized after a promotion.
- Read [Project Status](docs/PROJECT_STATUS.md), [Roadmap](docs/ROADMAP.md), and [Build Guide](docs/BUILD.md) before making stage claims.

## Start here

1. [Project Status](docs/PROJECT_STATUS.md)
2. [Roadmap](docs/ROADMAP.md)
3. [Build Guide](docs/BUILD.md)
4. Relevant stage specification under `docs/`
