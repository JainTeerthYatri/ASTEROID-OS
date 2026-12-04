# Stage 4D — Kernel Security Foundation

**Status:** IN PROGRESS — specification and implementation baseline  
**Base:** `main` at the Stage 0–4 promotion commit  
**Working branch:** `stage-4d-security`  
**Scope boundary:** Kernel and process security foundations only. Driver framework work belongs to Stage 4E; networking and packet firewall work belongs to Stage 4F.

## Objective

Establish enforceable, testable security boundaries before the graphical desktop and application platform are introduced. This stage must build on the existing Ring 3 process and address-space implementation; it must not claim that ASTEROID OS is fully secure or network-protected.

## Existing security mechanisms (baseline, not new Stage 4D completion)

- Ring 3 user process entry and return.
- Per-process address spaces and CR3 switching.
- User/supervisor page permission checks.
- User stack mappings marked non-executable.
- ELF loader rejection of writable+executable load segments.
- Bounded copy-from-user/copy-to-user helpers.
- User-mode exception isolation and process reaping.
- Host tests with AddressSanitizer and UndefinedBehaviorSanitizer, plus QEMU boot tests.

## Stage 4D requirements and acceptance criteria

### 4D.1 — Threat model and privilege boundary
- Document kernel, user process, syscall, memory, boot input, and persistent-storage trust boundaries.
- Define explicit invariants for CPL3-to-CPL0 entry, interrupt return, user memory access, and process teardown.
- No user-supplied pointer may be dereferenced directly by privileged code.

### 4D.2 — Syscall boundary hardening
- Audit every syscall for caller privilege, argument range, integer overflow, bounded copying, and authorization.
- Centralize safe user-range validation and copy operations.
- Reject invalid pointers, non-canonical ranges, overflowed ranges, and unmapped/non-user pages without kernel faults.
- Ensure output pointers are validated before writes; do not pass user pointers to internal kernel APIs that write through them.
- Use stable negative error results for rejected operations.
- Add malformed-pointer, boundary, zero-length, maximum-length, and cross-page tests.

### 4D.3 — Process isolation and memory policy
- Preserve W^X: no user mapping may be writable and executable simultaneously.
- Ensure user mappings cannot expose supervisor pages.
- Ensure address-space teardown cannot free active or shared kernel mappings.
- Add tests for cross-process read/write isolation and permission transitions.
- Review syscall/interrupt return state and privilege selectors.

### 4D.4 — Capability and authorization foundation
- Define a small explicit capability vocabulary for console I/O, input, filesystem read, filesystem write, filesystem delete, and process wait.
- Default to deny for operations not explicitly granted.
- Bind grants to process identity and ensure they are cleared on process reaping.
- Enforce capabilities at syscall dispatch, not only in user-space conventions.
- Keep the initial bootstrap process policy explicit and minimal.

### 4D.5 — Security regression suite
- Add host-side tests for policy decisions and pointer-range arithmetic.
- Add QEMU self-tests for syscall rejection, process isolation, W^X, and fault containment.
- Run the complete existing Boot Pipeline and CodeQL workflow.
- Record any test or hardware coverage that cannot yet be performed.

## Out of scope for 4D

- Network interface drivers, TCP/IP, packet filtering, connection tracking, or a live firewall (Stage 4F).
- General hardware driver framework and device-specific drivers (Stage 4E).
- Secure Boot firmware enrollment or physical firmware configuration.
- A claim of protection against physical attacks, firmware compromise, speculative-execution attacks, or all unknown vulnerabilities.

## Completion gate

Stage 4D is complete only when each applicable requirement above has an implementation, a regression test, and a passing CI/QEMU result. Documentation alone does not satisfy an implementation requirement. No stage is described as 100% secure; the report will state the exact tested scope and remaining limitations.

## Action plan

1. Audit current syscall and user-memory paths against 4D.1–4D.3.
2. Implement safe user-range/copy primitives and remove unsafe pointer paths.
3. Add per-process capability storage and lifecycle handling.
4. Enforce capability checks at each privileged syscall operation.
5. Add host tests and QEMU self-test markers for negative and positive cases.
6. Run the complete CI pipeline, inspect logs, fix regressions, and rerun.
7. Update this document, the roadmap, and project status with measured results.
8. Prepare a reviewable pull request; do not merge it into `main` automatically.
