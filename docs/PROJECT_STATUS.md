# ASTEROID OS — Project Status

**Last audited:** 7 December 2026  
**Development branch:** `management-asteroid-os`  
**Stable branch:** `main` (promoted after Stage 4B review)  
**Backup branch:** `backup-asteroid-os` (synchronized with the promoted stable commit)

## Current stage

**Current work: Stage 4F.9.3 — OpenSSL runtime, authenticated time, and X.509 trust integration (in progress).** Stage 4F.9.2 Ring 3 TCP end-to-end payload exchange and readiness/wait behavior are complete and runtime-verified. The capability-gated Ring 3 random-byte syscall passes QEMU tests, including capability denial and fail-closed no-RDSEED behavior. OpenSSL 3.5.10 LTS static archives and the selected freestanding TLS/PQC/RAND/Roughtime/time-snapshot link probe pass with zero unresolved symbols in the selected path; the full archive inventory still contains 53 broader external symbols. The kernel-backed OpenSSL RAND adapter, strict X.509 policy smoke tests, and ML-KEM-768 round-trip smoke test pass in Ring 3 QEMU on checkpoint e4b38601. Roughtime v1 request/response verification, a monotonic snapshot helper, and a same-subnet TCP query client over Ring 3 streams are implemented; positive/negative signed-response fixtures now pass in the Ring 3 QEMU smoke suite; public live-server transport and production server-list provisioning remain unvalidated; the Roughtime client waits for the TCP CONNECTED event before sending, and the complete six-response/two-pass exchange passes in QEMU against three deterministic test peers. Public live-server transport and production server-list provisioning remain open. Three-server/two-pass consensus, protected persistent anti-rollback, connecting authenticated UTC to X.509, and TLS 1.3 remain incomplete. Stage 4E — Driver Foundation remains complete for its documented x86-64 QEMU/CI scope. The management branch includes the bounded driver registry, reverse-start lifecycle shutdown, PCI discovery/BAR probing, I/O/MMIO/IRQ/DMA resource-claim validation, and a QEMU E1000 driver with DMA TX and stop/restart coverage. Final code commit `9156e1e7ea4e6582df499836271e85737fe596b7` passed Boot Pipeline run `47374948579` and CodeQL run `47374948562`. Physical-hardware qualification and unsupported device families are not claimed.


**Stage 4A — Display Foundation: COMPLETE AND INTEGRATED.**

**Stage 4B — 3D Graphics Foundation: COMPLETE (QEMU/software-reference scope).** Fixed-point math, camera/projection, clipping, bounded triangle rasterization, depth buffering, and a deterministic scene are integrated. Host tests, production QEMU boot/reboot/no-disk assertions, CI, CodeQL, and final source review passed. The scene uses aspect-correct projection for its 320×200 software target.

**Stage 4C — 2D Compositor Foundation: COMPLETE (foundation scope).** Bounded alpha-composited surfaces, layer ordering, damage tracking, keyboard focus, pointer hit-testing/callback routing, PS/2 mouse initialization/IRQ12 packet queue, host tests, and a QEMU compositor pointer-routing self-test are integrated. Boot Pipeline run `47284251114` and CodeQL run `47284251141` passed on commit `1b9562261041c062fcf05ecf1bab952835ffe1e8`. This does not instantiate a live desktop, window manager, or dock.

**Stage 4D — Kernel Security Foundation: COMPLETE (tested QEMU/CI scope).** Threat model and privilege boundaries documented; syscall user-memory handling and capability checks enforced; default-deny per-process capabilities and bootstrap grants integrated; W^X/ELF rejection, address-space isolation, Ring 3 fault containment, process reuse/reaping, and persistent-storage guards covered. Final implementation commit `a90579ec05d37a56eeac0da77d96da4b08fac272`; Boot Pipeline run `47366227400` and CodeQL run `47366227522` passed. Explicit coverage gaps and non-goals remain documented in `STAGE4D_KERNEL_SECURITY_FOUNDATION.md`.

## Stage 4F — Networking and Firewall (in progress)

The management branch contains the bounded Ethernet/IPv4/ARP/ICMP/UDP/TCP stack, default-deny firewall, anti-spoof and rate-limit controls, process-owned capability-gated sockets, and QEMU E1000 packet-flow tests. Stage 4F.1–4F.8 and the 4F.10 validation gate are complete for their documented QEMU/CI scope. The stack remains a constrained single-interface, same-subnet implementation; it is not a general-purpose POSIX networking stack.

### Stage 4F.9 secure transport sequence

- **4F.9.1 — Kernel entropy foundation:** ChaCha20-based kernel generator with RDSEED fail-closed seeding; not independently reviewed or FIPS validated.
- **4F.9.2 — End-to-end TCP communication:** COMPLETE. Ring 3 TCP payload exchange, stream readiness/wait syscall behavior, timeout/error handling, and socket close/cleanup have been runtime-verified.
- **4F.9.3 — Trusted time and certificates:** IN PROGRESS. OpenSSL 3.5.10 static archives and the selected freestanding dependency link probe pass; the selected TLS/PQC/RAND/Roughtime/time-snapshot path has zero unresolved symbols, while the full archive inventory contains 53 broader external symbols. The kernel-backed OpenSSL RAND adapter, strict X.509 chain/SAN/expiry/revocation smoke tests, and Ring 3 runtime execution pass in QEMU. Roughtime v1 request building, delegated Ed25519 verification, Merkle proof checking, nonce/replay checks, an in-memory monotonic snapshot helper, and a same-subnet TCP query client over Ring 3 streams are implemented; positive/negative signed-response fixtures and deterministic six-response consensus aggregation tests pass in Ring 3 QEMU; consensus aggregation now verifies every sample's signer key ID against the pinned server selected for that measurement. A deterministic three-peer TCP test harness has been added, but the complete six-response QEMU exchange is not yet verified. Public live-server transport, image-pinned production server-list provisioning, reboot-resistant anti-rollback, and authenticated-time-to-X.509 integration remain open.
- **4F.9.4 — TLS 1.3 over Ring 3 TCP:** NOT STARTED; the custom BIO is currently only represented in the link probe. A real handshake and certificate-verification integration are still required.
- **4F.9.5 — ML-KEM integration:** PARTIAL SMOKE TEST ONLY. ML-KEM-768 key generation, encapsulation, and decapsulation execute successfully in QEMU through OpenSSL. Hybrid TLS group negotiation and independent interoperability tests remain open.
- **4F.9.6 / 4F.9.7:** ML-DSA and broader interoperability/security validation remain later gates.

### Latest security and integration audit — 6 December 2026

- The syscall user-memory audit found that Ring 3 kernel-side reads needed an effective user-page permission check. The address-space walker now requires PRESENT|USER at every paging level, the leaf read path checks USER, and QEMU emits USER_READ_SUPERVISOR_DENIED_OK.
- The ELF loader now maps a bounded 64 KiB user stack as USER|WRITABLE|NX and leaves the page below it unmapped as a guard. This fixed an observed OpenSSL QEMU page fault at the previous 4 KiB stack boundary.
- The latest fully passing OpenSSL runtime checkpoint is commit 2a97714b930a2ae029009164604dad0700c5a5e5: Boot Pipeline run 47754650924, OpenSSL Freestanding Port Probe run 47754651000, and CodeQL run 47754651720 all passed. QEMU logs include OPENSSL_RING3_RUNTIME_OK, RING3_RANDOM_READY_OK, capability-denial checks, STREAM_TCP_RING3_E2E_AND_WAIT_OK, and BOOT_OK. The OpenSSL smoke includes X.509 policy tests and ML-KEM-768 keygen/encap/decap.
- Freestanding Port Probe run 47671130109 passed after compiling/linking the Roughtime and trusted-time objects; selected link-probe unresolved-symbol count is zero. The complete archive external-symbol inventory is 53, not the stale 47-symbol count in the earlier status text.
- The Roughtime positive/negative signed-response fixture suite is now executed by the Ring 3 OpenSSL smoke program and passes in the latest Boot Pipeline. The latest fortified-libc build fix disables FORTIFY_SOURCE for those Ring 3 objects. The live-server transport and full six-response measurement sequence remain unvalidated.
Important limitations: no TLS 1.3 handshake, authenticated peer identity, network Roughtime client, multi-server trusted-time consensus, reboot-resistant anti-rollback, production X.509 integration with authenticated UTC, or ML-DSA integration is complete. The current OpenSSL RAND_METHOD adapter is a deprecated compatibility bridge and needs provider-level review before production. The ChaCha20-based kernel generator is not independently audited or certified. Do not expose TCP services to untrusted networks or claim secure/quantum-safe transport. See `STAGE4F_NETWORKING_FIREWALL.md`, `STAGE4F9_SECURE_TRANSPORT_DECISION.md`, `STAGE4F9_3_TRUSTED_TIME_CERTIFICATES.md`, and `STAGE4F_SECURITY_REVIEW.md`.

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
