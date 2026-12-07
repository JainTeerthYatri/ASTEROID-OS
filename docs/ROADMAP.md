# ASTEROID OS roadmap

**Development branch:** `management-asteroid-os`  
**Current verified position (7 December 2026):** Stages 4A–4E complete for their documented test scopes; Stage 4F.1–4F.8 and 4F.10 complete for the documented QEMU/CI scope; 4F.9.2 complete; 4F.9.3 in progress with OpenSSL RAND/X.509/ML-KEM and positive/negative Roughtime signed-response plus deterministic six-response consensus tests passing; public live-server transport and production server-list provisioning remain open; the client waits for TCP CONNECTED before sending, and the complete six-response/two-pass exchange passes in QEMU against three deterministic test peers. Public live-server transport and production server-list provisioning remain open.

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
- [ ] 4F.9.3 OpenSSL 3.5.10 runtime, Roughtime v1 authenticated time, monotonic rollback/expiry policy, and strict X.509 integration (kernel-backed RAND adapter and X.509 policy smoke pass in QEMU; Roughtime verifier/snapshot, same-subnet TCP client, and three-server/two-pass measurement code are implemented, but positive/negative signed-response fixture tests now pass in the Ring 3 QEMU smoke suite; live-server transport and the complete six-response sequence, image-pinned server provisioning, protected persistent anti-rollback, and authenticated-time-to-X.509 integration remain open)
- [ ] 4F.9.4 TLS 1.3 over ASTEROID Ring 3 TCP streams using a real custom BIO and QEMU handshake
- [ ] 4F.9.5 vetted ML-KEM hybrid TLS integration and interoperability tests (ML-KEM-768 keygen/encap/decap smoke test passes; protocol integration remains open)
- [ ] 4F.9.6 ML-DSA certificate/signature integration
- [ ] 4F.9.7 end-to-end interoperability and security validation
- [x] 4F.10 QEMU E1000 packet-flow validation, sanitizer regression, CodeQL, no-RDSEED fail-closed test, and internal pre-4G security review

Stages 4F.1–4F.8 and 4F.10 are complete for the implemented QEMU/CI scope. Stage 4F.9.2 end-to-end Ring 3 TCP communication is complete and runtime-verified. Stage 4F.9.3 remains in progress: OpenSSL 3.5.10 static archives and the selected freestanding TLS/PQC/RAND/Roughtime/time-snapshot link probe pass with zero unresolved symbols in the selected path; the full archive inventory still lists 53 broader external symbols. The kernel-backed OpenSSL RAND adapter, strict X.509 chain/SAN/expiry/revocation smoke tests, and ML-KEM-768 round-trip execute successfully in Ring 3 QEMU on checkpoint e4b386014a. Roughtime v1 request/response verification, an in-memory monotonic snapshot helper, and a same-subnet TCP query client over Ring 3 streams are implemented; the positive/negative signed-response QEMU fixture suite and deterministic six-response consensus helper tests now pass; a deterministic three-peer TCP QEMU harness is present, but its full six-response runtime test has not yet passed. Public live-server transport and production image-pinned server provisioning remain open. Consensus validation binds each sample to the configured pinned server key and randomized server order; image-pinned server provisioning, protected persistent anti-rollback, and authenticated-time-to-X.509 integration remain unfinished. Stage 4F.9.4 TLS 1.3 is not implemented; 4F.9.5 is smoke-tested but not integrated into TLS. No secure transport or quantum-safe claim is made until implementation, QEMU tests, CodeQL, Boot Pipeline, and interoperability/security review all pass.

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
