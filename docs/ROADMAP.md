# ASTEROID OS roadmap

**Development branch:** `management-asteroid-os`  
**Current verified position:** Stages 4A–4E complete for their documented test scopes; Stage 4F approved and in progress; Stages 4G–5 not started.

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

### Stage 4F — Networking & Firewall (approved — in progress)
- [x] Freeze initial architecture: bounded Ethernet parsing, default-deny ASTEROID Firewall, explicit rule ordering, counters, and fail-closed invalid-input handling
- [x] Add Ethernet II parser with one 802.1Q VLAN tag and reject unsupported stacked tags/length frames
- [x] Add bounded firewall rule core and host sanitizer test suite
- [x] Enforce firewall decisions on E1000 ingress and egress; add bounded polling and mocked-device tests
- [ ] Integrate receive/transmit packet path with E1000 and enforce ingress/egress policy
- [x] Add strict ARP and IPv4 header parsing with checksum and fragmentation rejection
- [ ] Add ARP cache/reply policy and IPv4 delivery
- [x] Add strict UDP datagram/checksum and ICMP Echo Request/Reply parsers
- [ ] Add ICMP response policy and UDP endpoint delivery
- [x] Add strict TCP header/options/checksum parser
- [ ] Implement bounded TCP state machine, connection tracking, and socket-facing API
- [x] Add ordered stateless IPv4 source/destination, protocol, and TCP/UDP port selectors
- [ ] Add connection tracking, anti-spoof checks, and rate limiting
- [ ] Integrate standards-based authenticated encryption and post-quantum key establishment/signatures after crypto review
- [ ] Complete malformed-packet, fuzz, QEMU network, Boot Pipeline, and CodeQL verification

See `STAGE4F_NETWORKING_FIREWALL.md` for the approved architecture, crypto requirements, limitations, and completion gate. The checked items describe committed code, not yet passing CI.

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
