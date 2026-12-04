# ASTEROID OS roadmap

**Development branch:** `management-asteroid-os`  
**Current verified position:** Stage 4A and Stage 4B complete; Stage 5 not started.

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

### Stage 4C — 2D Compositor Foundation (in progress)
- [ ] Bounded alpha-composited UI surfaces with clipping and host tests
- [ ] Window/layer model, z-order, and damage-region redraw
- [ ] Keyboard focus and pointer-event routing
- [ ] QEMU integration and compositor boot assertions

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
