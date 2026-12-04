# ASTEROID OS — Project Status

**Last audited:** 4 December 2026  
**Development branch:** `management-asteroid-os`  
**Stable branch:** `main` (owner approval required for promotion)  
**Backup branch:** `backup-asteroid-os` (leave untouched)

## Current stage

<badge>Stage 4A complete</badge> **Stage 4A — Display Foundation** is implemented and integrated into `management-asteroid-os`.

<badge color="info">Stage 4B approved</badge> **Stage 4B — 3D Graphics Foundation** is the next active milestone. Its scope is documented and owner-approved; the renderer implementation has not yet been completed. Do not mark Stage 4B complete until its code, tests, QEMU validation, CI, CodeQL, and review criteria pass.

## Verified implemented capabilities

- Limine boot and kernel initialization; QEMU bootable ISO pipeline.
- Physical and virtual memory management, kernel heap, interrupt/exception handling, timer, and scheduler.
- Isolated user processes, Ring 3 entry/return, syscall dispatch, process lifecycle/reaping, and static ELF64 execution.
- Initial argument/environment stack ABI and nonblocking child wait/reap behavior.
- Read-only ustar initramfs, VFS lookup/read/stat/list operations, and filesystem-backed static ELF launch.
- Prototype primary-master ATA PIO LBA28 block device and writable ASTFS persistent store, exercised using a dedicated QEMU virtual disk.
- Initial Ring 3 serial-console shell.
- Stage 4A validated Limine RGB framebuffer API: 24/32-bit output, bounds-checked pixel writes, clipped rectangles, clear operation, and framebuffer self-tests.

## Stage 4A validation

The integrated Stage 4A commit is `a172e79ae252c7665d19489097e323663fb51022`. The management-branch Boot Pipeline run `47150392593` completed successfully.

This validates the tested QEMU/CI path; it does not establish physical-hardware display compatibility or GPU acceleration.

## Stage 4B remaining work

- Define graphics math types and coordinate conventions.
- Implement and test vector/matrix operations.
- Implement camera transforms and projection/clipping.
- Implement bounded CPU triangle rasterization and depth buffering.
- Render a deterministic 3D test scene through the Stage 4A framebuffer.
- Add serial markers, malformed/boundary tests, QEMU assertions, CI and CodeQL validation.
- Review the integrated diff before declaring completion.

The two owner-approved boot and desktop visual designs are final product requirements. They must not be redesigned or treated as completed interfaces merely because their specifications exist.

## Not implemented

- Functional graphical desktop, compositor, window manager, and dock.
- Production GPU/display drivers or hardware-accelerated graphics.
- Game compatibility/runtime and gaming dashboard.
- AI platform and local/cloud inference integration.

## Hardware and resource targets

- Minimum RAM target: **8 GB**.
- Minimum storage target: **64 GB**.
- Maximum base installation target: **12 GB**.

These are engineering targets, not measured guarantees or current benchmarks.

## Storage safety

ASTFS and ATA PIO are prototypes. Do not use them on disks containing personal data. Current checks are not a substitute for reliable physical-device identification, explicit format authorization, partition discovery, and hardware qualification.

## Status policy

A stage is complete only when its implementation is present on the management branch and all stage-specific tests and review criteria pass. A plan, design document, compile, or successful unrelated workflow is not sufficient.
