# ASTEROID OS — Project Status

**Last audited:** 4 December 2026  
**Development branch:** `management-asteroid-os`  
**Stable branch:** `main` (promoted after Stage 4B review)  
**Backup branch:** `backup-asteroid-os` (synchronized with the promoted stable commit)

## Current stage

**Stage 4E — Driver Foundation: IMPLEMENTATION INTEGRATED; FINAL BOOT PIPELINE GATE PENDING.** The management branch includes the bounded driver registry, reverse-start lifecycle shutdown, PCI discovery/BAR probing, resource-claim validation, and a QEMU E1000 driver with DMA TX and stop/restart coverage. Host sanitizer tests and production QEMU tests passed on commit `6268448f0da31582a10c6f9d4e505362802735b3`; CodeQL passed on latest code commit `9156e1e7ea4e6582df499836271e85737fe596b7`. The latest Boot Pipeline run `47374948579` was still running at the time of this audit, so Stage 4E is not yet marked complete.


**Stage 4A — Display Foundation: COMPLETE AND INTEGRATED.**

**Stage 4B — 3D Graphics Foundation: COMPLETE (QEMU/software-reference scope).** Fixed-point math, camera/projection, clipping, bounded triangle rasterization, depth buffering, and a deterministic scene are integrated. Host tests, production QEMU boot/reboot/no-disk assertions, CI, CodeQL, and final source review passed. The scene uses aspect-correct projection for its 320×200 software target.

**Stage 4C — 2D Compositor Foundation: COMPLETE (foundation scope).** Bounded alpha-composited surfaces, layer ordering, damage tracking, keyboard focus, pointer hit-testing/callback routing, PS/2 mouse initialization/IRQ12 packet queue, host tests, and a QEMU compositor pointer-routing self-test are integrated. Boot Pipeline run `47284251114` and CodeQL run `47284251141` passed on commit `1b9562261041c062fcf05ecf1bab952835ffe1e8`. This does not instantiate a live desktop, window manager, or dock.

**Stage 4D — Kernel Security Foundation: COMPLETE (tested QEMU/CI scope).** Threat model and privilege boundaries documented; syscall user-memory handling and capability checks enforced; default-deny per-process capabilities and bootstrap grants integrated; W^X/ELF rejection, address-space isolation, Ring 3 fault containment, process reuse/reaping, and persistent-storage guards covered. Final implementation commit `a90579ec05d37a56eeac0da77d96da4b08fac272`; Boot Pipeline run `47366227400` and CodeQL run `47366227522` passed. Explicit coverage gaps and non-goals remain documented in `STAGE4D_KERNEL_SECURITY_FOUNDATION.md`.

## Verified implemented capabilities

- Limine boot and kernel initialization; QEMU bootable ISO pipeline.
- Physical and virtual memory management, kernel heap, interrupt/exception handling, timer, and scheduler.
- Isolated user processes, Ring 3 entry/return, syscall dispatch, process lifecycle/reaping, and static ELF64 execution.
- Initial argument/environment stack ABI and nonblocking child wait/reap behavior.
- Read-only ustar initramfs, VFS lookup/read/stat/list operations, and filesystem-backed static ELF launch.
- Prototype primary-master ATA PIO LBA28 block device and writable ASTFS persistent store, exercised using a dedicated QEMU virtual disk.
- Initial Ring 3 serial-console shell.
- Stage 4A validated Limine RGB framebuffer API: 24/32-bit output, bounds-checked pixel writes, clipped rectangles, clear operation, and framebuffer self-tests.
- Stage 4C bounded 2D compositor: alpha blending, clipping, layer z-order, damage regions, keyboard focus, pointer routing, and PS/2 mouse input foundation. Host and production QEMU self-tests pass.
- Stage 4E driver foundation: bounded registry and lifecycle, reverse-start shutdown, I/O/MMIO/IRQ/DMA claim validation, PCI enumeration/BAR probing, E1000 MMIO/DMA mapping, and QEMU E1000 MAC/link/TX/RX-polling API. The QEMU E1000 TX and stop/restart path is tested; the latest branch revision still awaits its final Boot Pipeline result.

## Stage 4A validation

The integrated Stage 4A commit is `a172e79ae252c7665d19489097e323663fb51022`. The management-branch Boot Pipeline run `47150392593` completed successfully.

This validates the tested QEMU/CI path; it does not establish physical-hardware display compatibility or GPU acceleration.

## Stage 4B validation

- Q16.16 math, camera, perspective, clipping, bounded rasterizer, and depth tests passed.
- Production QEMU boot, persistent reboot, and no-disk boot each emitted `GRAPHICS_3D_SCENE_RENDER_OK` and `BOOT_OK`.
- Boot Pipeline and CodeQL passed on the promoted Stage 4B commit.
- The test scene is a software-rendered reference, not a desktop compositor or GPU driver.

The two owner-approved boot and desktop visual designs are final product requirements. They must not be redesigned or treated as completed interfaces merely because their specifications exist.

## Stage 4E validation

- Boot Pipeline run `47374832580` and CodeQL run `47374832784` passed on commit `6268448f0da31582a10c6f9d4e505362802735b3`.
- CodeQL run `47374948562` passed on latest code commit `9156e1e7ea4e6582df499836271e85737fe596b7`.
- Boot Pipeline run `47374948579` was still in progress at this audit. Stage 4E remains in progress until it passes on the same final revision.

## Not implemented

- Live graphical desktop session, window manager, and dock (the compositor/input foundation is complete, but is not yet instantiated as the desktop).
- Hardware GPU acceleration and physical-hardware display qualification.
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
