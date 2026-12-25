# ASTEROID OS — Project Status

**Last audited:** 7 December 2026  
**Development branch:** `management-asteroid-os`  
**Stable branch:** `main` (promoted after Stage 4B review)  
**Backup branch:** `backup-asteroid-os` (synchronized with the promoted stable commit)

## Current stage

**Current work: Stage 4F.9.6 — ML-DSA certificate/signature integration.** Stage 4F.9.1 entropy and 4F.9.2 Ring 3 TCP are implemented and QEMU-tested within their documented limits. Stages 4F.9.3–4F.9.5 pass the deterministic QEMU integration gate: six Roughtime TCP measurements across three pinned test peers, authenticated in-memory time snapshots, strict X.509 chain/SAN/validity/CRL checks, classical TLS 1.3 over the custom Ring 3 TCP BIO, and hybrid TLS 1.3 using X25519MLKEM768 with bidirectional application data. Boot Pipeline and CodeQL passed on commit c19a9fdbd95d28c1f1fa077d5c67819715d37156; the OpenSSL 3.5.10 freestanding port probe passed on the immediately preceding implementation commit.

Stage 4F.9.6 adds runtime ML-DSA-65 key generation and an ML-DSA-signed root/leaf X.509 chain, including strict TLS-server purpose, authentication-level and SAN checks. The first QEMU implementation run passed; the negative-hostname case is being tightened to reinitialize its single-use OpenSSL verification context before final qualification.

Production qualification remains open: public Roughtime endpoint qualification and image-pinned trust-anchor provisioning, persistent anti-rollback, physical entropy qualification, secure key storage/erasure, independent TLS interoperability, fuzzing, sanitizer coverage, performance measurement, and external cryptographic review. No FIPS validation or production quantum-safe guarantee is claimed.

### Latest security and integration audit — 25 December 2026

- Development remains confined to management-asteroid-os; main and backup-asteroid-os were not modified.
- Commit c19a9fdbd95d28c1f1fa077d5c67819715d37156: Boot Pipeline run 51772367223 and CodeQL run 51772367273 passed. The Boot Pipeline verified three production TLS 1.3 sessions, three hybrid X25519MLKEM768 sessions, the Roughtime quorum, persistent filesystem reboot scenarios, and no-RDSEED fail-closed boot.
- Commit 68e4dc5361200ce39f7f2b5a1bbd9681326eccb9: OpenSSL Freestanding Port Probe run 51803384829, Boot Pipeline run 51803384773, and CodeQL run 51803384848 passed. Ring 3 runtime smoke generated ML-DSA-65 root and leaf keys, signed and verified certificates, validated a strict TLS-server chain and SAN identity, and rejected a signature under the wrong key.
- A follow-up correctness fix reinitializes X509_STORE_CTX before the negative hostname assertion; the verification context is single-use. The dedicated MLDSA65_CERT_AUTH_RING3_OK serial marker is added so later QEMU runs assert this path explicitly.
- OpenSSL 3.5.10 is the selected implementation. The kernel ChaCha20-based PRNG remains unaudited and is not claimed as a certified CSPRNG or a production TLS entropy provider. QEMU RDSEED emulation does not qualify physical hardware entropy.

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
