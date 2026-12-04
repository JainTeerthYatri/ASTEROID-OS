# Stage 4E — Driver Foundation

**Status:** IN PROGRESS — the kernel driver registry, resource-claim validation, lifecycle callbacks, and initial built-in driver integration are under implementation on `management-asteroid-os`.  
**Sequence:** Stage 4D Security Foundation → Stage 4E Driver Foundation → Stage 4F Networking & Firewall → Stage 4G Security Audit → Stage 5 GUI. Stage 5 remains blocked until 4D–4G are verified.

## Objective

Replace scattered device initialization with a kernel-owned driver model that validates hardware-resource claims, tracks driver state, supports safe initialization/shutdown, and rejects conflicting or malformed registrations. Drivers remain trusted kernel code; this stage does not introduce user-loadable kernel modules.

## Approved scope

- A bounded driver registry with stable handles, driver classes, explicit resource claims, and lifecycle states.
- Resource validation for I/O ports, MMIO ranges, IRQs, and DMA channels; overlapping claims are rejected unless an exact shared I/O-port claim is explicitly declared by both drivers.
- Safe init, rollback after failed initialization, stop, unregister, and reverse-order shutdown.
- Kernel-only registration and authorization boundaries; no user process may register or load a driver.
- Memory and hardware-range validation before device access.
- Managed storage, display, keyboard, mouse, and network device drivers.
- Fault containment for failed or malformed driver registrations, duplicate drivers, and resource conflicts.
- Host sanitizer tests and QEMU tests for actual built-in driver startup and lifecycle state.

## 4E.1 Driver model and registry

- [x] Define driver classes and lifecycle states.
- [x] Define bounded descriptors, resource claims, and generation-tagged handles.
- [x] Implement duplicate-name rejection, resource validation, and conflict detection.
- [x] Implement start/stop/unregister/shutdown-all and failed-init rollback.
- [x] Add host tests for lifecycle, stale handles, capacity, invalid ranges, conflicts, and explicit shared I/O ports.

## 4E.2 Built-in driver lifecycle integration

- [x] Route PIT timer, PS/2 keyboard, PS/2 mouse, ATA block device, and Limine framebuffer initialization through the driver manager.
- [x] Add safe shutdown callbacks for timer, keyboard, mouse, ATA, and framebuffer.
- [x] Declare I/O-port and IRQ claims for legacy devices; shared PIC/PS/2 controller ports are explicit.
- [ ] Verify final QEMU boot markers and CodeQL for the integrated registry revision.

## 4E.3 PCI discovery and hardware resource validation

- [ ] Add bounded PCI configuration-space access and device enumeration.
- [ ] Validate vendor/device IDs, class/subclass, header type, BAR encoding, IRQ line, and bus-master policy before binding.
- [ ] Add safe MMIO mapping/unmapping with cache-disable/write-through attributes and checked physical ranges.
- [ ] Reject malformed, overlapping, unaligned, or unsupported BARs without enabling bus mastering.

## 4E.4 Network interface driver foundation

- [ ] Add a bounded network-device interface for MAC address, link state, transmit, and receive polling.
- [ ] Add a supported QEMU NIC driver and descriptor/buffer ownership checks.
- [ ] Keep packet protocol stacks, sockets, routing, firewall policy, and network services for Stage 4F.

## 4E.5 Regression and failure handling

- [ ] Verify that conflicting resources and duplicate registrations are rejected before hardware callbacks execute.
- [ ] Verify that failed initialization invokes rollback, leaves the driver FAILED, and does not expose it as RUNNING.
- [ ] Verify that shutdown releases or disables device resources and that stale handles cannot control replacement drivers.
- [ ] Run host ASan/UBSan tests and the complete QEMU boot/reboot/no-disk matrix.
- [ ] Document unsupported buses/devices and the limits of the current hardware isolation model.

## Security and implementation limits

- Driver descriptors and callbacks are trusted kernel inputs. The registry is not a sandbox for malicious ring-0 code.
- No third-party or user-space driver loading, hotplug, SMP locking, IOMMU isolation, or DMA sandbox is claimed.
- DMA-capable drivers must use kernel-owned buffers with checked physical addresses; bus mastering remains disabled until a driver has validated and initialized its rings.
- PCI configuration mechanism 1 is the initial x86 path; unsupported PCIe ECAM/ACPI routing and non-x86 buses remain out of scope unless explicitly implemented.
- Networking protocol and firewall behavior belong to Stage 4F.

## Completion gate

Stage 4E is complete only when the built-in device paths are managed, PCI discovery and a QEMU-tested network interface driver are integrated, resource and lifecycle failures are covered by tests, and the final Boot Pipeline and CodeQL runs pass on the final management-branch revision. Documentation or registry-only tests do not complete the stage.
