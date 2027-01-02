# ORBITRON OS roadmap

**Development branch:** `management-ORBITRON-OS`  
**Current verified position (2 January 2027):** Stages 4A–4E and 4F.1–4F.8/4F.10 remain complete for their documented QEMU/CI scopes. Stages 4F.9.1–4F.9.6 pass their deterministic QEMU integration gates, including Roughtime quorum, authenticated-time X.509 policy, classical and hybrid TLS 1.3 over Ring 3 TCP, and ML-DSA-65 certificate-signature validation. Stage 4F.9.7 has passed independent GnuTLS TLS 1.3 echo interoperability and bounded ASan/UBSan libFuzzer campaigns for TLS ClientHello (100k), fragmented TLS records (100k), Roughtime responses (100k), X.509/CRL DER (200k), X.509 chain verification (200k), and CRL-chain verification (200k). The 10-second handshake ceiling and OPENSSL_cleanse primitive test also pass. On 1 January 2027, the Roughtime delegated-key validity check was hardened to require the full authenticated interval (midpoint ± radius) to fit inside the delegated key's validity window; Boot Pipeline run `53154357830`, CodeQL run `53154357871`, and OpenSSL Freestanding Port Probe run `53154357869` all passed on commit `972567026dee9062dbda46bcc3c5fc3b6ec71044`. These bounded CI campaigns do not replace longer-duration fuzzing, performance benchmarks, private-key erasure review, production trust/entropy qualification, or external security review. The 2 January 2027 follow-up added five genuine Ed25519-signed Roughtime delegated-key boundary cases and a deterministic 512-case malformed-response mutation campaign against the production verifier. Boot Pipeline #1288 / CodeQL #909 passed on `38f775681be374444dd41e1e4cacb5958abd26e6`; after wiring mutation safety into the pipeline, Boot Pipeline #1290 / CodeQL #911 passed on `28912d1654487e9216138e09fbd54b050dc34738`.

## Stage 0 — Repository foundation
- [x] Establish project repository and source layout
- [x] Add freestanding kernel starter sources
- [x] Add automated compile check

## Stage 1 — Bootable foundation
- [x] Integrate Limine boot protocol
- [x] Link a valid x86-64 kernel ELF
- [x] Produce a bootable ISO
- [x] Boot and debug in QEMU
- [x] Add basic serial/debug output and PS/2 keyboard input

## Stage 2 — Kernel core
- [x] Physical and virtual memory management
- [x] Interrupt descriptor table and exception handling
- [x] PIT timer and hardware interrupt delivery
- [x] Kernel heap and core diagnostics
- [x] Cooperative task scheduler and context switching
- [x] Timer-driven preemptive scheduling and stack-based context switching

## Stage 3 — OS services
- [x] Process registry, process lifecycle, isolated user processes, and process reaping
- [x] Initial syscall ABI, DPL-3 gate, and kernel-side dispatch tests
- [x] Dedicated per-process kernel stacks and TSS RSP0 switching
- [x] User-accessible page mapping and effective U/S permission verification
- [x] Address-space creation, CR3 switching, and address-space isolation tests
- [x] Ring 3 process entry, isolation, exception handling, and return path
- [x] Static ELF64 x86-64 loading and isolated user executable launch
- [x] Initial argc/argv/envp and auxiliary-vector stack ABI; nonblocking child WAITPID/reap semantics
- [x] Read-only ustar initramfs and VFS lookup/read/stat/directory-list operations
- [x] Filesystem-backed static ELF64 executable launch
- [x] Prototype ATA PIO LBA28 block device and persistent writable ASTFS store
- [x] Initial Ring 3 serial-console shell with bounded console/VFS syscalls and boot self-test

## Stage 4 — Display and graphics

### Stage 4A — Display Foundation
- [x] Integrate validated Limine RGB framebuffer output API
- [x] Support validated 24-bit and 32-bit framebuffer formats
- [x] Add bounds-checked pixel writes, clipped rectangles, and clear operation
- [x] Add framebuffer self-tests for format, bounds, clipping, and invalid metadata
- [x] Integrate into management branch and pass the integrated QEMU Boot Pipeline

### Stage 4B — 3D Graphics Foundation
- [x] Define graphics types and coordinate conventions
- [x] Implement and test vector/matrix primitives
- [x] Implement camera transform, projection, and clipping rules
- [x] Add bounded CPU triangle rasterizer and depth buffer
- [x] Render deterministic 3D test scene through Stage 4A framebuffer
- [x] Add serial markers and malformed/boundary tests
- [x] Pass production QEMU boot/reboot/no-disk pipeline, CI, CodeQL, and final code review

Stage 4B validates the software-rendered reference path only. Hardware GPU drivers, physical display qualification, and the desktop compositor remain future work.

### Stage 4C — 2D Compositor Foundation (complete)
- [x] Bounded alpha-composited UI surfaces with clipping and host tests
- [x] Window/layer model, stable z-order, and bounded damage-region tracking
- [x] Keyboard focus and pointer-event routing to focused/topmost visible layers
- [x] PS/2 auxiliary mouse initialization, IRQ12 delivery, packet decoding, and bounded event queue
- [x] QEMU compositor pointer-routing assertion plus production boot/reboot/no-disk checks
- [x] Host tests, production kernel build, Boot Pipeline, and CodeQL

Stage 4C is a reusable compositor/input foundation, not a running desktop session. The production kernel currently verifies pointer routing with a boot self-test; it does not yet instantiate the owner-approved graphical desktop or a live window manager.

### Stage 4D — Kernel Security Foundation (complete)
- [x] Document assets, untrusted inputs, trust boundaries, privilege transitions, and teardown invariants
- [x] Harden checked user-address arithmetic and bounded user-copy paths
- [x] Enforce syscall privilege, pointer, size, and capability checks with stable negative errors
- [x] Implement default-deny per-process capabilities, bootstrap grants, and reap cleanup
- [x] Preserve user/supervisor isolation, NX stacks, ELF W^X rejection, and Ring 3 fault containment
- [x] Add host sanitizer tests and QEMU syscall, process isolation, reuse/reap, malformed ELF, and storage guard regressions
- [x] Pass Boot Pipeline run `47366227400` and CodeQL run `47366227522` on the final Stage 4D implementation

Stage 4D is complete for the tested QEMU/CI scope. Exhaustive syscall fuzzing, SMP, DMA/IOMMU, secure boot, and physical-hardware security qualification remain explicitly out of scope or future work; see `STAGE4D_KERNEL_SECURITY_FOUNDATION.md`.

### Stage 4E — Driver Foundation (complete — tested QEMU/CI scope)
- [x] Bounded driver registry, generation-tagged handles, resource claims, lifecycle rollback, and reverse-start shutdown
- [x] Manage PIT, PS/2 keyboard/mouse, ATA, Limine framebuffer, PCI discovery, and QEMU E1000 through the driver manager
- [x] Validate PCI device class/header, BAR encoding/range, and bus-master policy; map E1000 MMIO with cache controls
- [x] Add E1000 MAC/link/TX/RX-polling operations, DMA descriptor ownership checks, and QEMU TX plus stop/restart assertions
- [x] Add ASan/UBSan tests for duplicate and conflicting I/O/MMIO/DMA claims, failed-init rollback, stale handles, PCI BAR probing, and lifecycle order
- [x] Pass Boot Pipeline run `47374948579` and CodeQL run `47374948562` on final code commit `9156e1e7ea4e6582df499836271e85737fe596b7`

The E1000 hardware path is currently QEMU-focused and polling-only. Physical hardware qualification, additional NIC families, USB/audio/GPU drivers, IOMMU/DMA isolation, and network protocols/firewall policy are not claimed. See `STAGE4E_DRIVER_FOUNDATION.md`.

### Stage 4F — Networking and Firewall (in progress)
- [x] 4F.1 Ethernet II parser, one 802.1Q VLAN tag, bounded frame size, fixed packet pool, ordered firewall rules, default-deny policy, and saturating counters
- [x] 4F.1a E1000 polling ingress and egress send gate; bounded receive poll budget; kernel-owned packet buffers
- [x] 4F.2 strict ARP and IPv4 parser foundation with malformed/boundary tests
- [x] 4F.3 checksum/length parser foundation for ICMP Echo, UDP, and TCP (parser-only; no endpoint delivery or TCP state machine)
- [x] 4F.4 ARP cache/reply, local IPv4 delivery, ICMP Echo responses, and bounded UDP endpoint delivery
- [x] 4F.5 fixed-capacity, direction-aware UDP tracking and TCP SYN/SYN-ACK/ACK state tracking, sequence/ACK-window validation, reverse-flow admission, idle expiry, RST teardown, and fail-closed table exhaustion
- [x] 4F.6 IPv4 subnet/host-address anti-spoof validation, ARP probe restrictions, solicited-only ARP cache learning/conflict rejection, and fixed-capacity IPv4/ARP token-bucket rate limiting
- [x] 4F.7 process-capability-gated UDP bind/unbind/send/receive APIs, bounded user copies, and socket teardown on process exit
- [x] 4F.8 bounded TCP passive/active connection state machine and capability-gated socket API (peer-window-aware fixed-buffer profile), only after timeout/exhaustion tests
- [x] 4F.9.1 kernel entropy foundation (ChaCha20-based generator; RDSEED failure is fail-closed; independent cryptographic review remains outstanding)
- [x] 4F.9.2 Ring 3 TCP end-to-end payload exchange, readiness/wait semantics, timeout/error handling, and socket cleanup (runtime-verified)
- [x] 4F.9.3 OpenSSL 3.5.10 runtime, six-query/three-operator Roughtime TCP quorum, authenticated in-memory time snapshot, and strict X.509 chain/SAN/validity/mandatory-CRL policy — deterministic QEMU integration gate passed; production server/trust-anchor provisioning and persistent anti-rollback remain open
- [x] 4F.9.4 TLS 1.3 over ASTEROID Ring 3 TCP using the custom BIO, authenticated peer policy, and bidirectional application-data QEMU test
- [x] 4F.9.5 hybrid TLS 1.3 using X25519MLKEM768, with both endpoints restricted to the hybrid group and negotiated-group verification in QEMU
- [x] 4F.9.6 ML-DSA-65 certificate/signature integration — Ring 3 generates ML-DSA-65 root/leaf keys, signs and verifies the X.509 chain, enforces TLS-server purpose/authentication level/SAN, and rejects wrong-host and wrong-signing-key cases
- [ ] 4F.9.7 independent interoperability and security qualification — GnuTLS 3.8.3 TLS 1.3 echo interop, six bounded ASan/UBSan libFuzzer campaigns (TLS ClientHello, fragmented TLS records, Roughtime, X.509/CRL DER, X.509 chain, CRL chain), 10-second handshake ceiling, and OPENSSL_cleanse zeroing smoke pass; longer-duration fuzzing, performance baselines, private-key erasure review, and external cryptographic review remain open
- [x] 4F.10 QEMU E1000 packet-flow validation, sanitizer regression, CodeQL, no-RDSEED fail-closed test, and internal pre-4G security review

Stages 4F.1–4F.8 and 4F.10 are complete for the implemented QEMU/CI scope. Stage 4F.9.2 is runtime-verified. Stages 4F.9.3–4F.9.6 pass their deterministic QEMU integration gates: Roughtime TCP quorum, authenticated-time X.509 validation, classical TLS 1.3, hybrid X25519MLKEM768 TLS 1.3 with bidirectional data, and ML-DSA-65 signed certificate-chain validation. Stage 4F.9.7 has passed GnuTLS 3.8.3 TLS 1.3 echo interoperability, an 8,192-case ASan/UBSan TLS ClientHello mutation smoke, a 10-second handshake ceiling, and a zeroing test for OPENSSL_cleanse. Coverage-guided fuzzing, full latency/throughput and packet-loss benchmarks, private-key erasure review, production Roughtime/trust-anchor provisioning, persistent anti-rollback, physical entropy qualification, and external cryptographic review remain open. No production quantum-safe or FIPS claim is made.

### Later graphics work (not started)
- [ ] Display/input/USB/audio hardware support
- [ ] GPU discovery, driver research, and supported hardware acceleration path

## Stage 5 — ASTEROID experience (not started)
- [ ] Implement the owner-approved desktop shell and floating dock
- [ ] Gaming dashboard and Light / Balanced / Beast profiles
- [ ] Performance monitor and game launcher
- [ ] Reproduce the owner-approved final desktop design without redesign

## Stage 6 — AI platform (not started)
- [ ] Local inference runtime feasibility and porting
- [ ] Cloud AI integration
- [ ] Resource-aware model and workload management
- [ ] AI interface integration within the approved desktop design

All future capabilities are goals until implemented and tested. The approved boot and desktop designs are final requirements, not permission to substitute a different design. Intel UHD graphics shares system memory; software optimization cannot turn integrated graphics into a dedicated GPU.
