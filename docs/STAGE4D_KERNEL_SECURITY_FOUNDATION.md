# Stage 4D — Kernel Security Foundation

**Status:** IN PROGRESS  
**Development branch:** `management-asteroid-os`  
**Promotion policy:** Stage 4D remains on the management branch until the complete revised Stage 4 (4D–4G) is finished and approved for promotion.

## Objective
Establish enforceable kernel and process security boundaries before the graphical interface and application platform are introduced.

## Baseline mechanisms to preserve and audit
- Ring 3 user process execution and return.
- Per-process address spaces and CR3 switching.
- User/supervisor page permission checks.
- Non-executable user stack mappings.
- ELF writable+executable segment rejection.
- Bounded user-copy helpers.
- User-mode fault isolation and process reaping.
- Existing ASan/UBSan host tests and QEMU boot tests.

## Acceptance requirements

### 4D.1 Threat model and privilege boundary
Document kernel, process, syscall, memory, boot-input and persistent-storage trust boundaries. Define invariants for privilege transitions, interrupt returns, user-memory access and process teardown.

### 4D.2 Syscall boundary hardening
Audit every syscall for privilege, pointer validity, integer overflow, bounded copying and authorization. Never dereference an untrusted user pointer directly. Reject non-user, non-canonical, overflowed, unmapped and non-user-mapped ranges safely. Validate output buffers before writing. Use stable negative error codes.

### 4D.3 Process isolation and memory policy
Preserve W^X, prevent user access to supervisor mappings, verify address-space teardown, and test cross-process isolation and permission transitions.

### 4D.4 Capability and authorization foundation
Define explicit capabilities for console I/O, input, filesystem read/write/delete and process wait. Default deny; bind grants to process identity; clear grants on process reaping; enforce at privileged syscall dispatch. Define an explicit minimal bootstrap policy.

### 4D.5 Security regression suite
Add host tests for policy and pointer arithmetic, plus QEMU tests for syscall rejection, process isolation, W^X and fault containment. Run existing boot/reboot/fault-isolation pipelines and document coverage gaps.

## Out of scope
Network drivers, TCP/IP, packet filtering and a live firewall (Stage 4F); general driver framework (Stage 4E); physical firmware configuration and secure-boot enrollment. No claim of total security or immunity from unknown vulnerabilities.

## Completion gate
Each applicable requirement needs implementation, regression coverage and passing CI/QEMU evidence. Documentation alone does not complete a requirement.

## Action plan
1. Audit syscall and user-memory paths.
2. Harden safe user-range and copy primitives.
3. Implement per-process capabilities and lifecycle handling.
4. Enforce authorization at syscall dispatch.
5. Add host and QEMU negative/positive security tests.
6. Run the complete CI pipeline, fix failures and rerun.
7. Update roadmap and status with measured results.
8. Report exact completed scope and limitations.
