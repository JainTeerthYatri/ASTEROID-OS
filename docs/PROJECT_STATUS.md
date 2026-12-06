# ASTEROID OS — Project Status

**Last audited:** 4 December 2026  
**Development branch:** `management-asteroid-os`  
**Stable branch:** `main` (promoted after Stage 4B review)  
**Backup branch:** `backup-asteroid-os` (synchronized with the promoted stable commit)

## Current stage

**Current work: Stage 4F — Networking and Firewall (foundation integrated; validation and remaining protocol work in progress).** Stage 4E — Driver Foundation remains complete for its documented x86-64 QEMU/CI scope. The management branch includes the bounded driver registry, reverse-start lifecycle shutdown, PCI discovery/BAR probing, I/O/MMIO/IRQ/DMA resource-claim validation, and a QEMU E1000 driver with DMA TX and stop/restart coverage. Final code commit `9156e1e7ea4e6582df499836271e85737fe596b7` passed Boot Pipeline run `47374948579` and CodeQL run `47374948562`. Physical-hardware qualification and unsupported device families are not claimed.


**Stage 4A — Display Foundation: COMPLETE AND INTEGRATED.**

**Stage 4B — 3D Graphics Foundation: COMPLETE (QEMU/software-reference scope).** Fixed-point math, camera/projection, clipping, bounded triangle rasterization, depth buffering, and a deterministic scene are integrated. Host tests, production QEMU boot/reboot/no-disk assertions, CI, CodeQL, and final source review passed. The scene uses aspect-correct projection for its 320×200 software target.

**Stage 4C — 2D Compositor Foundation: COMPLETE (foundation scope).** Bounded alpha-composited surfaces, layer ordering, damage tracking, keyboard focus, pointer hit-testing/callback routing, PS/2 mouse initialization/IRQ12 packet queue, host tests, and a QEMU compositor pointer-routing self-test are integrated. Boot Pipeline run `47284251114` and CodeQL run `47284251141` passed on commit `1b9562261041c062fcf05ecf1bab952835ffe1e8`. This does not instantiate a live desktop, window manager, or dock.

**Stage 4D — Kernel Security Foundation: COMPLETE (tested QEMU/CI scope).** Threat model and privilege boundaries documented; syscall user-memory handling and capability checks enforced; default-deny per-process capabilities and bootstrap grants integrated; W^X/ELF rejection, address-space isolation, Ring 3 fault containment, process reuse/reaping, and persistent-storage guards covered. Final implementation commit `a90579ec05d37a56eeac0da77d96da4b08fac272`; Boot Pipeline run `47366227400` and CodeQL run `47366227522` passed. Explicit coverage gaps and non-goals remain documented in `STAGE4D_KERNEL_SECURITY_FOUNDATION.md`.

## Stage 4F — Networking and Firewall (in progress)

The management branch contains a bounded kernel networking foundation: Ethernet II/one-tag VLAN parsing, fixed packet buffers, a 32-rule first-match default-deny firewall, strict ARP/IPv4/ICMP/UDP/TCP parsers, local-subnet ARP cache/reply and IPv4 delivery, ICMP Echo replies, bounded UDP endpoint delivery, process-owned UDP sockets, and a bounded TCP passive/active socket profile. UDP/TCP syscalls are capability-gated and validate user buffers; sockets are tied to process ownership and cleaned up at process exit. The existing Stage 4E QEMU E1000 polling driver is reused. Egress and ingress both pass through firewall policy.

Recent hardening adds configured-interface subnet validation, solicited-only ARP cache learning, rejection of unsolicited ARP replies, ARP conflict counters, ARP token-bucket limits, TCP conntrack sequence/ACK window checks, peer-advertised TCP send-window handling, a ChaCha20-based boot PRNG seeded from Limine values plus RDSEED, and a live QEMU E1000 ARP plus UDP DNS request/response test. Host ASan/UBSan tests cover parsers, delivery, endpoint queues, connection tracking, anti-spoof/rate limits, TCP sockets, and ChaCha20 known-answer behavior. Boot Pipeline runs [47639869053](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47639869053) and [47639942146](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47639942146), plus CodeQL runs [47639869048](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47639869048) and [47639942232](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47639942232), passed. The QEMU matrix verifies the live E1000 ARP/UDP DNS flow and the no-RDSEED fail-closed path.

Important limitations remain: one configured IPv4 interface, same-subnet traffic only, no DHCP, gateway routing, IPv6, IP fragmentation/options, TCP options/window scaling/SACK/congestion control, or general POSIX socket ABI. TCP buffers are fixed at 512 bytes with one outstanding data segment. TCP initial sequence generation now uses a ChaCha20-based PRNG seeded from Limine best-effort entropy plus RDSEED; this is not independently audited or a certified CSPRNG. No TLS, AEAD secure channel, peer identity validation, ML-KEM, or ML-DSA integration exists. Stage 4F.10 automated validation and internal review have passed; Stage 4F.9 remains blocked pending reviewed entropy/randomness, user-space runtime, trusted time/trust-store, and vetted TLS/PQ integration. Do not expose TCP services to untrusted networks or claim quantum-safe transport. Stage 4F overall remains in progress. See `STAGE4F_NETWORKING_FIREWALL.md`, `STAGE4F9_SECURE_TRANSPORT_DECISION.md`, and `STAGE4F_SECURITY_REVIEW.md`.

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
- Stage 4E driver foundation: bounded registry and lifecycle, reverse-start shutdown, I/O/MMIO/IRQ/DMA claim validation, PCI enumeration/BAR probing, E1000 MMIO/DMA mapping, and QEMU E1000 MAC/link/TX/RX-polling API. The QEMU E1000 TX and stop/restart path is tested on final Stage 4E implementation commit `9156e1e7ea4e6582df499836271e85737fe596b7`; its Boot Pipeline and CodeQL runs passed.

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

- Final code commit: `9156e1e7ea4e6582df499836271e85737fe596b7`.
- Boot Pipeline run `47374948579`: passed, including host sanitizer tests, PCI/driver-manager tests, production kernel build, QEMU boot, persistent reboot, no-disk boot, and E1000 lifecycle restart/MAC identity assertions.
- CodeQL run `47374948562`: passed on the same code revision.
- Stage 4E is complete for the documented QEMU/CI scope; physical-hardware qualification remains outside this claim.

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
