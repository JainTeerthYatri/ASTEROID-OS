# ASTEROID OS — Project Status

**Last audited:** 3 December 2026  
**Current development branch:** `main`  
**Current milestone:** Stage 3 foundation complete; Stage 4 has not started.

## What works now

- The kernel boots in QEMU.
- Memory management and isolated user processes are implemented.
- Static ELF user programs can run.
- The read-only initramfs and VFS work.
- Persistent storage is integrated with the VFS.
- The initial user-mode command shell starts.
- Boot Pipeline and CodeQL passed on the audited main commit.

## What is still future work

- Graphical desktop and window manager
- Production-ready graphics and hardware drivers
- GPU acceleration
- Gaming compatibility/runtime
- AI platform and user-facing AI tools

## Hardware and storage targets

- Minimum RAM target: **8 GB**
- Minimum storage target: **64 GB**
- Maximum base OS installation target: **12 GB**

These are design targets, not current performance measurements.

## Important storage warning

ASTFS and the ATA PIO driver are prototypes. Do not use them on a disk containing personal data. Formatting now checks that its reserved sectors are blank, but safe disk identification and explicit formatting authorization are still required.

## How to follow progress

1. Check the latest **Boot Pipeline** and **CodeQL** runs in GitHub Actions.
2. Read the stage document for the subsystem being changed.
3. Treat a feature as complete only when its code is merged and its required tests pass.
4. Stage 4 begins only after the project owner approves it.
