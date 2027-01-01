# ORBITRON OS resource and storage budget

## Hard storage target

The installed base ORBITRON OS system must fit within **12 GB maximum**. For engineering accounting, use a conservative cap of **12,288 MiB** for the complete base-system partition footprint. This is a product requirement, not a claim about the current prototype.

The cap applies to the complete installed operating-system experience: boot files, kernel, core userland, required system services, essential drivers, desktop shell, built-in utilities, recovery components, and required compatibility/runtime components.

## Minimum hardware and memory targets

- Minimum supported system memory: **8 GB RAM**.
- Minimum supported system storage: **12 GB** (the approved maximum base-installation target; actual free space required for installation will be specified separately).
- The baseline must support integrated graphics; dedicated GPUs are optional accelerators, not a requirement to boot or use the core OS.
- Support both local and cloud AI workflows. Local model weights and datasets remain optional user-managed downloads and are not included in the base installation.
- Working engineering target for the core console OS at idle: **500 MiB RAM or less**, with no desktop compositor, game, or AI model loaded. This is a target to measure, not a current benchmark or guarantee.
- The desktop's idle memory budget must be measured separately after the compositor and display stack exist. Do not claim the 500 MiB core target as the full desktop target without measurements.
- Report kernel memory, user-process memory, page tables, caches, and integrated-GPU shared/reserved memory separately so the measurements are not misleading.
- Validate memory use on the minimum **8 GB RAM** hardware profile, not only in high-memory virtual machines. The **12 GB** figure is the maximum base-installation storage target, not the RAM minimum.

## What is not part of the base OS image

- User-installed games and their game assets.
- User documents, media, downloads, and other personal data.
- Optional AI model weights and datasets downloaded by the user.
- Optional development toolchains and SDKs that are not required to boot or use the base OS.

These items must be stored as optional/user-managed content. The OS must not silently bundle large game libraries or AI model weights into the base installation.

## Engineering rules

1. Track installed size by component and measure the actual installed footprint in CI/release builds.
2. Prefer small modular packages, shared libraries, compression for distribution, and on-demand optional components.
3. Avoid duplicate runtimes, bundled copies of libraries, unnecessary background services, and permanent caches.
4. Set explicit limits and cleanup policies for shader caches, package caches, logs, crash dumps, and temporary update files.
5. Keep recovery and rollback capability within the same 12 GB budget or document a separately user-selected recovery medium.
6. Do not trade away security, driver correctness, or system stability merely to hit the size target.

## Gaming and AI performance goals

- Keep idle CPU, memory, disk I/O, and background process usage low.
- Use hardware-accelerated graphics paths and vendor-supported drivers where available.
- Build a modular game compatibility/runtime layer and test titles individually, including input, audio, graphics, controller, anti-cheat, and suspend/resume behavior.
- Offer selectable performance profiles only when the underlying controls are measurable and safe.
- Keep AI runtimes modular; download model weights separately and allow users to select models appropriate for their available RAM, storage, and accelerator.

## Honest compatibility and performance policy

ASTEROID OS aims to provide a smoother and more efficient gaming and AI experience, but it cannot promise that every Windows game will run or outperform Windows. Compatibility depends on game APIs, anti-cheat policy, GPU drivers, firmware, and publisher support. Performance claims must be based on repeatable benchmarks against the same hardware, game version, settings, and workload.

## Current status

The 12 GB cap and performance goals are requirements for future product engineering. The current repository is an early kernel prototype; it does not yet contain the complete userland, desktop, graphics drivers, game runtime, or AI platform, so a meaningful installed-size or gaming-performance measurement is not available yet.
