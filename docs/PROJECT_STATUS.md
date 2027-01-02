# ORBITRON OS — Project Status

**Last audited:** 2 January 2027  
**Development branch:** `management-ORBITRON-OS`  
**Stable branch:** `main` (promoted after Stage 4B review)  
**Backup branch:** `backup-ORBITRON-OS` (synchronized with the promoted stable commit)

## Current stage

**Current work: Stage 4F.9.7 — independent interoperability and security qualification.** Stages 4F.9.1–4F.9.6 pass their deterministic QEMU integration gates. This includes Ring 3 TCP, the three-peer/six-measurement Roughtime test quorum, authenticated in-memory trusted time, strict X.509 chain/SAN/validity/mandatory-CRL verification, classical TLS 1.3 over the custom Ring 3 TCP BIO, hybrid TLS 1.3 using X25519MLKEM768, and ML-DSA-65 signed root/leaf certificate verification with positive and negative identity/signature checks.

Stage 4F.9.7 has a separate GnuTLS 3.8.3 TLS 1.3 echo peer interoperating with the ORBITRON OpenSSL 3.5.10 client over Ring 3 TCP. The current Boot Pipeline also runs coverage-guided libFuzzer campaigns under ASan/UBSan for TLS ClientHello (100,000-run cap), fragmented TLS records (100,000-run cap), Roughtime responses (100,000-run cap), X.509/CRL DER (200,000-run cap), X.509 chain verification (200,000-run cap), and CRL-chain verification (200,000-run cap). The verified 31 December run completed all these fuzz steps, the 10-second QEMU handshake ceiling, and the OPENSSL_cleanse zeroing primitive test. These are bounded CI campaigns, not long-duration continuous fuzzing, throughput/packet-loss benchmarks, or proof of private-key lifecycle erasure.

Latest verification — 1 January 2027: commit `972567026dee9062dbda46bcc3c5fc3b6ec71044` requires the complete authenticated Roughtime interval (midpoint ± radius) to remain within the delegated key validity bounds. Boot Pipeline run `53154357830` passed all steps, including the Roughtime and X.509/CRL sanitizer fuzz campaigns, graphics, memory, PCI, network/firewall, TCP, trusted-time, production kernel build, QEMU boot checks, and artifact upload. CodeQL run `53154357871` and OpenSSL Freestanding Port Probe run `53154357869` also passed.

Latest verification — 2 January 2027: commits `9909277`, `945342c`, `aadc6b0`, and `38f7756` added configurable Ed25519-signed Roughtime responses, five production-verifier delegated-key validity-boundary cases, the Boot Pipeline regression step, and host OpenSSL development headers. Boot Pipeline run `53160967908` (#1288) and CodeQL run `53160967911` (#909) passed on `38f775681be374444dd41e1e4cacb5958abd26e6`. Commit `e452a903ad441d5778f87eb67e874599e3667127` added a deterministic 512-case Roughtime response mutation campaign; commit `28912d1654487e9216138e09fbd54b050dc34738` wired it into the Boot Pipeline. Boot Pipeline run `53163052851` (#1290) and CodeQL run `53163052773` (#911) passed. The mutation campaign is bounded crash-safety coverage, not a substitute for continuous coverage-guided fuzzing or independent protocol review.\n\nProduction qualification remains open: public Roughtime endpoint and trust-anchor provisioning, persistent anti-rollback, physical entropy qualification, longer-duration/continuous fuzzing beyond the bounded CI campaigns, latency/throughput and packet-loss benchmarks, private-key lifecycle/erasure review, and external cryptographic review. No FIPS validation or production quantum-safe guarantee is claimed.

### Latest security and integration audit — 25 December 2026

- Development remains confined to management-ORBITRON-OS; main and backup-ORBITRON-OS were not modified.
- Commit 6000903dd4a878cb75658da32f67544e1da3aaf9: Boot Pipeline run 51807702627, CodeQL run 51807702535, and OpenSSL Freestanding Port Probe run 51807702571 all passed.
- QEMU production serial logs verified OPENSSL_CLEANSE_ZEROING_RING3_OK, TLS_HANDSHAKE_PERF_BOUNDS_OK, MLDSA65_CERT_AUTH_RING3_OK, GNUTLS_TLS13_RING3_INTEROP_OK, and TLS13_HYBRID_RING3_E2E_OK on all three production boot passes; persistent reboot, divide, and invalid-opcode scenarios also passed.
- Commit b2ad411a384a7d296282862c5650e63d8cf71bb5 passed 8,192 deterministic TLS 1.3 ClientHello mutations against an ASan/UBSan-instrumented OpenSSL 3.5.10 build with no sanitizer finding. The test is a bounded deterministic mutation smoke, not coverage-guided fuzzing.
- Commit 879ccc1d235ee2e6d45909cc57c3c8de6b67efa6 added the independent GnuTLS 3.8.3 TLS 1.3 echo peer; its Boot Pipeline, CodeQL, and OpenSSL port-probe checks passed.
- Commit 2a6764bac6e7e945e36aef4697f63f727d2b66a7 introduced coverage-guided TLS ClientHello fuzzing. Its first Clang UBSan run stopped on OpenSSL 3.5.10's typed-stack callback crossing the generic OPENSSL_sk_pop_free(void *) boundary (pd_free in crypto/property/property_parse.c via crypto/stack/stack.c:440). The follow-up disables only UBSan's function-type check; AddressSanitizer and all other UndefinedBehaviorSanitizer checks remain enabled. The callback diagnostic remains an upstream review item.
- The 10-second handshake bound is a coarse regression ceiling, not a latency/throughput benchmark. The OPENSSL_cleanse test verifies a test buffer is zeroed; it does not prove all private-key copies are erased. The kernel ChaCha20-based PRNG remains unaudited and is not a certified CSPRNG or production TLS entropy provider.

### Latest ORBITRON CI verification — 31 December 2026

- Branch head: `9d5501deed574a5c91a0253880be36b8976cfde5` (`Fix VFS release identity checks after ORBITRON rebrand`).
- Boot Pipeline run `52981740119`: **SUCCESS**; the `build-and-boot` job and all steps passed, including TLS/Roughtime/X.509 fuzzing, graphics, memory, PCI, networking/firewall, TCP, trusted-time, GDT/IDT/exception self-tests, and artifact upload.
- CodeQL run `52981740109`: **SUCCESS**.
- OpenSSL Freestanding Port Probe run `52981740074`: **SUCCESS**.
- The boot fix changed two VFS release-identity assertions from the former `AS` prefix to the current `OR` prefix. No claim is made here that production hardware, public trusted-time provisioning, private-key erasure, or external cryptographic review is complete.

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
- Maximum base installation target: **12 GB**.

These are engineering targets, not measured guarantees or current benchmarks.

## Storage safety

ASTFS and ATA PIO are prototypes. Do not use them on disks containing personal data. Current checks are not a substitute for reliable physical-device identification, explicit format authorization, partition discovery, and hardware qualification.

## Status policy

A stage is complete only when its implementation is present on the management branch and all stage-specific tests and review criteria pass. A plan, design document, compile, or successful unrelated workflow is not sufficient.
