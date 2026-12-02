# ASTEROID OS roadmap

## Stage 0 — Repository foundation
- [x] Establish project repository and source layout
- [x] Add freestanding kernel starter sources
- [x] Add automated compile check

## Stage 1 — Bootable foundation
- [ ] Integrate Limine boot protocol
- [ ] Link a valid x86-64 kernel ELF
- [ ] Produce a bootable ISO
- [ ] Boot and debug in QEMU
- [ ] Add basic serial/debug output and keyboard input

## Stage 2 — Kernel core
- [ ] Physical and virtual memory management
- [ ] Interrupt descriptor table and exception handling
- [ ] Timer and basic scheduler
- [ ] Kernel heap and core diagnostics

## Stage 3 — OS services
- [ ] Processes, system calls, and multitasking
- [ ] Filesystem and storage layer
- [ ] User-mode foundation and shell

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
