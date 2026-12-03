# ASTEROID OS roadmap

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
- [x] Kernel process registry, PIDs, parent IDs, task-slot reuse, and process exit lifecycle
- [x] Initial system-call ABI, DPL-3 interrupt gate, and kernel-side dispatch tests
- [x] Dedicated per-process kernel stacks and TSS RSP0 switching
- [x] User-accessible page mapping and effective U/S permission verification
- [x] Address-space creation, shared supervisor kernel mappings, CR3 switching, and same-VA isolation self-test
- [x] User-mode process entry, isolation, and return path
- [x] Initial static ELF64 x86-64 loader and isolated user executable launch
- [x] Initial argc/argv/envp and auxiliary-vector stack ABI; nonblocking parent WAITPID/reap semantics
- [x] Read-only ustar initramfs mounted through a sector-based RAM block device
- [x] VFS path lookup, metadata, directory listing, and file reads
- [x] Filesystem-backed static ELF64 executable launch
- [x] ATA PIO LBA28 primary-master block device and persistent writable ASTFS on-disk store (dual checksummed metadata copies, copy-on-write replacement, bounded file operations, flush support)
- [x] Initial serial-console user-mode shell with bounded console/VFS syscalls and boot self-test

## Stage 4 — Hardware and graphics
- [ ] Input, USB, audio, and display drivers
- [ ] 2D compositor and display stack
- [ ] GPU acceleration research and supported hardware path

## Stage 5 — ASTEROID experience
- [ ] Approved desktop shell and floating dock
- [ ] Gaming dashboard and Light / Balanced / Beast profiles
- [ ] Performance monitor and game launcher

## Stage 6 — AI platform
- [ ] Local inference runtime feasibility and porting
- [ ] Cloud AI integration
- [ ] Resource-aware model and workload management

All future capabilities are goals until implemented and tested. Intel UHD graphics shares system memory; software optimization cannot turn integrated graphics into a dedicated GPU.
