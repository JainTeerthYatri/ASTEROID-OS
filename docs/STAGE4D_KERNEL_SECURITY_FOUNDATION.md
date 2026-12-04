# Stage 4D — Kernel Security Foundation

**Status:** COMPLETE — implementation, threat model, regression coverage, Boot Pipeline, and CodeQL are verified on the management branch.  
**Development branch:** `management-asteroid-os`  
**Promotion policy:** Promotion to `main` is proposed together with Stage 4E in PR #41; the PR remains subject to final validation and merge. Stages 4F and 4G remain subsequent development stages.

## Objective

Establish enforceable kernel and process security boundaries before the graphical interface and application platform are introduced.

## 4D.1 Threat model and privilege boundary

### Protected assets

- Kernel text/data, interrupt stacks, process records, scheduler state, page tables, and kernel heaps/stacks.
- Per-process address spaces, user stacks, executable mappings, and process identity/capability state.
- VFS namespace, initramfs contents, persistent ASTFS metadata and file data.
- Kernel control flow and the integrity of privilege transitions and process teardown.

### Untrusted inputs

- Ring 3 instruction streams, syscall numbers and arguments, user pointers, lengths, and path strings.
- ELF images and executable files read from VFS, including malformed headers, segment tables, entry points, and W+X segment requests.
- Persistent-storage contents, which may be stale, malformed, incomplete, or affected by interrupted writes.
- Device/interrupt input and boot-provided module metadata. These are validated before use where the current subsystem provides validation.

### Trust boundaries

1. **User/kernel boundary:** Ring 3 enters the kernel through the DPL-3 `int 0x80` syscall gate or through an exception/interrupt. Syscall dispatch distinguishes user-originated frames and rejects privileged operations from non-user callers.
2. **Privilege-transition stack:** Ring 3 entry/return uses the TSS RSP0 kernel stack configured for the current task. Per-process kernel stacks are distinct and checked with a guard region before reaping.
3. **User-memory boundary:** Syscall code copies user input through the current process address space. Checked user-address addition prevents overflow and crossing the lower-canonical user limit. Copy-out requires a writable user mapping.
4. **Executable boundary:** ELF loading validates image/table bounds, segment permissions, entry-point placement, and rejects writable+executable segments. User stacks are mapped writable and non-executable.
5. **Process boundary:** Each process receives its own address space and scheduler context. CR3 and TSS kernel-stack state follow the scheduled task. A faulting Ring 3 process is retired without intentionally halting the kernel.
6. **Storage boundary:** User paths and file payloads are copied into bounded kernel buffers before VFS/persistent-storage operations. VFS path checks and persistent-filesystem bounds/rollback checks remain part of the trust boundary.

### Security invariants

- Never directly dereference a user-provided pointer in syscall dispatch.
- Validate user address arithmetic before adding offsets; reject non-user, non-canonical, overflowed, unmapped, or insufficiently writable ranges.
- Bound syscall path and payload sizes before allocation or copying.
- Do not create a user mapping that is both writable and executable; keep user stacks NX and supervisor mappings inaccessible from Ring 3.
- A process capability is checked at the privileged syscall boundary and is not inherited implicitly by newly created user processes.
- Only the kernel bootstrap context (PID 1) can grant capabilities, and grants are applied to READY user processes.
- Do not reap a process until its process state is EXITED, its scheduler task is TERMINATED, and its address space is no longer the active hardware/current CR3.
- Clear process metadata and capabilities on successful reap; reclaim the process kernel stack and owned address-space pages.
- A user-mode fault terminates/isolate the offending process; it must not be treated as a kernel-mode fault.

### Explicit limits of this threat model

The current design is a single-CPU QEMU-tested kernel foundation. It does not establish SMP safety, DMA/IOMMU isolation, secure-boot enforcement, physical-hardware compatibility, resistance to malicious firmware, or immunity from unknown vulnerabilities. Networking and a general driver framework are outside Stage 4D.

## 4D.2 Syscall boundary hardening

The syscall dispatcher in `kernel/core/syscall.c` uses the following policy:

| Syscall | Boundary and authorization |
|---|---|
| GETPID, TICKS | Read-only information; available to user processes. |
| EXIT | User-originated only; requires the kernel-maintained saved return-stack slot to exist and contain a nonzero continuation before returning through the trampoline. |
| WAITPID | User-originated only; requires `ASTEROID_CAP_PROCESS_WAIT`; returns status in the saved register frame rather than accepting a user output pointer. |
| WRITE | User-originated only; requires console-write capability; bounded to 4096 bytes and copied in fixed-size chunks. |
| READ | User-originated only; requires console-read capability; validates a writable user destination before copy-out. |
| LS, CAT | User-originated only; require filesystem-read and console-write capabilities; paths are copied byte-by-byte with checked address addition and a fixed maximum. |
| WRITEFILE | User-originated only; requires filesystem-write capability; bounds payload size, copies path and data into kernel-owned buffers, and reports storage-unavailable separately. |
| DELETEFILE | User-originated only; requires filesystem-delete capability; copies and validates the path before VFS access. |
| Unknown number | Returns the stable negative `ENOSYS` result. |

The shared checked-address helper is `asteroid_user_address_add` in `kernel/include/asteroid/user_range.h`. User-copy operations are routed through `asteroid_process_copy_from_user`, `asteroid_process_user_buffer_writable`, and `asteroid_process_copy_to_user`.

Negative syscall results currently use stable Linux-style values where applicable, including `-1` (operation/privilege rejection), `-2` (not found), `-5` (I/O failure), `-11` (not ready), `-12` (allocation failure), `-13` (permission denied), `-14` (bad user address), `-19` (storage unavailable), `-22` (invalid argument), and `-38` (unknown syscall).

`asteroid_process_get_info` is a kernel-internal API, not a syscall. Its output pointer is trusted kernel input; it deliberately does not use a high-half-only address heuristic because valid kernel identity-mapped buffers may be in the lower canonical half. Untrusted user pointers must use the dedicated user-copy APIs instead.

## 4D.3 Process isolation and memory policy

Implemented mechanisms and regression coverage include:

- Separate process address spaces and CR3 switching.
- Effective user/supervisor page permission checks and cross-process mappings at the same virtual address resolving to different physical pages.
- Writable, non-executable user stacks and executable, non-writable user code mappings.
- ELF rejection tests for malformed headers/tables, invalid entry points, overlapping segments, and W+X segments.
- Dedicated process kernel stacks, TSS RSP0 switching, kernel-stack guard verification, user-mode fault isolation, and safe process reaping.
- Repeated create/execute/exit/reap cycles with process-count and physical-page accounting checks.

## 4D.4 Capability and authorization foundation

Capabilities are explicit per-process bits:

- `ASTEROID_CAP_CONSOLE_WRITE`
- `ASTEROID_CAP_CONSOLE_READ`
- `ASTEROID_CAP_FILESYSTEM_READ`
- `ASTEROID_CAP_FILESYSTEM_WRITE`
- `ASTEROID_CAP_FILESYSTEM_DELETE`
- `ASTEROID_CAP_PROCESS_WAIT`

New user processes start with no capabilities. The kernel bootstrap context (PID 1) may grant a subset to a READY user process. The syscall dispatcher checks the required capability before entering the privileged operation. Reaping resets the process record and clears its capability mask.

### Minimal bootstrap policy

- **Shell self-test:** console write, filesystem read, filesystem write, and filesystem delete. It does not receive console read or process-wait authority.
- **Interactive shell:** console read/write and filesystem read/write/delete. It does not receive process-wait authority because the current shell has no process-spawn command.
- **ELF WAITPID regression children:** process-wait only, so the test reaches the invalid-child/parent validation branch and verifies its stable negative result.
- **Other user processes:** no implicit grants. Any future service must receive only the capabilities required for its declared functions.

## 4D.5 Security regression suite

### Host tests

- `tests/user_range_test.c` exercises zero offsets, valid boundary addresses, crossing the user limit, null output, and integer-overflow cases. CI builds/runs it with AddressSanitizer and UndefinedBehaviorSanitizer.
- Existing graphics/compositor sanitizer tests are retained as general memory-safety regression coverage; they are not substitutes for syscall-specific security tests.

### QEMU tests

The production, divide-by-zero, and invalid-opcode QEMU images exercise the kernel/process paths. The production path asserts, among other markers:

- Ring 3 entry/return, process address-space separation, process lifecycle and reaping.
- Capability default-deny, syscall capability enforcement, and capability cleanup after reap.
- Twelve process create/execute/exit/reap reuse cycles with memory accounting.
- Ring 3 invalid-opcode fault isolation.
- ELF argument/environment setup, multi-process isolation, WAITPID capability validation, and child reaping.
- ELF malformed-image and W+X rejection.
- User-shell path/data pointer guards, oversized-write rejection, persistent-storage operations, and read-only/no-disk boot behavior.
- Fresh persistent format, reboot readback, and failed-replacement rollback.

### Known coverage gaps

- The user-range host suite validates checked arithmetic but is not a full fuzzing campaign of every syscall argument combination.
- QEMU tests cover representative invalid path/data pointers and bounded payloads; exhaustive unmapped-page, canonical-address, and permission permutations for every syscall remain future test work.
- Capability tests cover default deny, explicit grants, syscall enforcement, and cleanup; there is not yet a capability delegation/revocation model beyond process teardown.
- No SMP race testing, DMA/IOMMU testing, hardware fault injection, formal verification, kernel-wide fuzzing, secure-boot validation, or hostile-firmware test environment is included.

## Out of scope

Networking/TCP/IP/packet filtering and a live firewall (Stage 4F); physical firmware configuration and secure-boot enrollment. The general driver framework is covered by the subsequent Stage 4E foundation. No claim of total security or immunity from unknown vulnerabilities.

## Completion evidence

- Final implementation commit: `a90579ec05d37a56eeac0da77d96da4b08fac272`.
- `docs/PROJECT_STATUS.md` and `docs/ROADMAP.md` record Stage 4D as complete on the management branch.
- Boot Pipeline run `47366227400`: **success** (full host, sanitizer, production QEMU, persistent reboot, no-disk, divide-by-zero isolation, and invalid-opcode isolation checks).
- CodeQL run `47366227522`: **success**.
- The final QEMU run emitted the process-reuse, Ring 3 fault-isolation, ELF multi-process, WAITPID reaping, user-shell capability, persistent-storage, and `BOOT_OK` markers.
- Host checked-user-address tests and sanitizer jobs passed in the same Boot Pipeline.
- An earlier run exposed intermittent ATA cache-flush failure during fresh-disk formatting. The final implementation adds bounded device-ready checks and three flush attempts while still failing closed if the drive reports ERR/DF; the final Boot Pipeline passed.

## Completion gate

Each applicable requirement needs implementation, regression coverage, and passing CI/QEMU evidence. Documentation alone does not complete a requirement. Stage 4D is complete for the tested QEMU/CI scope above; the explicit coverage gaps and out-of-scope items remain limitations, not claims of total security.

## Action plan

1. Audit syscall and user-memory paths.
2. Harden safe user-range and copy primitives.
3. Implement per-process capabilities and lifecycle handling.
4. Enforce authorization at syscall dispatch.
5. Add host and QEMU negative/positive security tests.
6. Run the complete CI pipeline, fix failures, and rerun.
7. Update roadmap and status with measured results.
8. Report exact completed scope and limitations.
