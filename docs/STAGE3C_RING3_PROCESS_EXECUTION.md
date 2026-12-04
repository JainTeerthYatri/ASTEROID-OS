> **Document status (4 December 2026):** This is the historical Stage 3C implementation record. The original "Deliberate limits" section below describes the earlier Stage 3C checkpoint and is superseded by the later Stage 3D.1 and Stage 3D.4–3D.6 sections in this same document, plus the current [Project Status](PROJECT_STATUS.md) and [Roadmap](ROADMAP.md). The current tree includes static ELF64 loading, argument/environment stack setup, nonblocking WAITPID/reap behavior, and filesystem-backed executable loading. Do not read the early checkpoint limitations as the current project status.

# Stage 3C — Ring 3 process execution

## Goal

Move from a boot-time Ring 3 smoke test to user-mode execution owned by ordinary processes.

## Current implementation

- `asteroid_process_create_user` creates a normal scheduled process and provisions a private user code page and user stack page in that process's address space.
- User code is copied into a supervisor-writable HHDM alias while its user mapping is read/execute (not user-writable).
- The user stack is user-writable and marked non-executable.
- The scheduler selects the process CR3 before switching to its kernel stack; the TSS RSP0 is updated for privilege transitions.
- `int 0x80` GETPID and EXIT are dispatched from CPL3. EXIT records the process exit code and redirects the interrupt return to the process's saved kernel continuation.
- The QEMU production, divide-error, and invalid-opcode variants require the two-process Ring 3 execution markers.

## Process lifecycle hardening

- Process creation prepares the address space, kernel stack, and (for Ring 3) code and stack pages before publishing a scheduler task as runnable.
- Scheduler task creation publishes its slot ID to the owning process record before the task becomes READY, avoiding a first-run PID lookup race.
- Failed user-page setup rolls back mapped and not-yet-mapped allocations.
- EXIT preserves process metadata in the EXITED state until the kernel reaps it.
- Reaping is permitted only after the scheduler marks the task TERMINATED and neither the active hardware CR3 nor the current scheduler context uses the process address space.
- Each process owns a dedicated 4 KiB PMM-backed kernel-stack page with a 64-byte low-end guard. Reaping verifies the guard, releases that page only after the scheduler has switched away, frees the private address space and owned user pages, and makes the process-table slot reusable. PIDs remain monotonic and are not reused.
- QEMU tests reap kernel and Ring 3 processes, then perform twelve create/execute/exit/reap cycles while checking that the process count returns to the bootstrap process and PMM free-page count is restored.

## Stage 3C.2 hardening

- CPU exceptions raised from CPL3 are converted into a negative process exit code (`-(vector + 1)`) and return through that process's saved kernel continuation; the same exceptions raised in CPL0 retain the kernel exception path.
- QEMU executes an intentional user-mode `ud2` and verifies the kernel remains alive, the process exits with the expected fault code, and the process can be reaped.
- The scheduler exposes both lifetime task creations (`asteroid_scheduler_task_count`) and current READY/RUNNING tasks (`asteroid_scheduler_active_count`); terminated reusable slots are excluded from the active count.
- Tests fill all seven non-boot process/scheduler slots, verify an eighth process is rejected, then reap all seven and check process count, active task count, and PMM free pages recover.
- Oversized user images are rejected before allocation; address-space teardown ownership rules are documented: `destroy(..., true)` is only for spaces whose mapped user pages are all owned by that space.

## Historical Stage 3C checkpoint limits

At the original Stage 3C checkpoint, user images were limited to one 4 KiB code page and one 4 KiB stack page. The later Stage 3D milestones below supersede this checkpoint by adding the static ELF64 loader, argv/envp/auxv setup, nonblocking WAITPID/reap behavior, and filesystem-backed executable loading. The system remains an early kernel-managed runtime, not a full POSIX environment.

## Validation markers

- `RING3_PROCESS_SPACES_READY_OK`
- `RING3_PROCESS_EXECUTION_OK`
- `PROCESS_REAP_KERNEL_OK`
- `RING3_PROCESS_REAP_OK`
- `PROCESS_REUSE_STRESS_OK`
- `RING3_FAULT_ISOLATION_OK`
- `SCHEDULER_ACCOUNTING_OK`
- `PROCESS_CAPACITY_STRESS_OK`
- `PROCESS_CREATE_ROLLBACK_OK`

The test starts two processes with identical virtual code/stack addresses, distinct private page-table roots, and verifies both terminate through the user EXIT syscall with exit code zero.

## Stage 3D.1 — Initial user-mode runtime and ELF64 loader

- Added a stable initial syscall number header for GETPID, TICKS, and EXIT. Unknown calls return negative ENOSYS (-38); this is an initial kernel ABI, not yet a full libc or POSIX ABI.
- Added a bounded ELF64 loader for little-endian x86-64 ET_EXEC images with validated program-header table bounds, PT_LOAD ranges, file/memory sizes, virtual-address bounds, page-alignment constraints, and a maximum of 32 program headers.
- Each load segment is mapped into the process-private address space. Segment pages are zero-initialized before file bytes are copied, so the memory tail (including BSS) starts zeroed.
- ELF segments requesting simultaneous write and execute permissions are rejected. Executable and writable segment permissions are applied independently; the user stack is writable and non-executable.
- The loader rejects overlapping PT_LOAD pages and images that overlap the reserved stack page. The entry point must lie inside an executable load segment.
- Added `asteroid_process_create_elf` to create a scheduled process from an in-memory ELF image. The image source is still supplied by the kernel/test harness; filesystem loading is not implemented.
- QEMU builds a minimal ELF64 executable in memory, launches it at CPL3, verifies successful EXIT and reaping with full PMM recovery, and checks malformed-image rejection without leaking resources.

### Stage 3D.1 validation markers

- `ELF64_LOAD_EXECUTION_OK`
- `ELF_REJECTION_ROLLBACK_OK`

### Stage 3D.1 limits

This first loader supports static ET_EXEC x86-64 images only. It does not support ET_DYN/PIE, dynamic linking, relocations, shared libraries, interpreters, TLS, command-line arguments, environment variables, auxv, filesystem reads, or a general-purpose user runtime. The ELF image must be provided as a complete in-memory buffer.

## Stage 3D.4–3D.6 — Initial process ABI, wait, and multi-image validation

- ELF launch now accepts bounded argument and environment arrays (up to 16 entries each; strings up to 127 bytes plus NUL).
- The initial x86-64 stack contains argc, argv pointers and terminator, envp pointers and terminator, and a minimal auxiliary vector with AT_PAGESZ, AT_ENTRY, and AT_NULL. The initial stack pointer is 16-byte aligned.
- User-memory initialization uses the address-space HHDM alias writer; it does not treat a physical address as a kernel virtual pointer.
- Added WAITPID syscall number 3. This first implementation is deliberately nonblocking: returns 0 when the owned child has exited and has been safely reaped, -11 while it is not yet waitable, and -10 for a non-child/invalid PID. On success, the exit status is returned in RDX. Blocking sleep/wakeup is deferred until scheduler wait queues exist.
- QEMU launches two ELF images with identical virtual layouts into distinct CR3 roots, checks argc and envp from Ring 3, waits for both, verifies exit status and page reclamation.
- Malformed-image coverage includes bad ELF magic, out-of-bounds program-header table, W+X segment, invalid entry point, and overlapping PT_LOAD pages. Each rejection must restore PMM pages and process count.

### Stage 3D.4–3D.6 validation markers

- `ELF_ARGV_ENVP_OK`
- `ELF_MULTI_PROCESS_ISOLATION_OK`
- `WAITPID_REAP_OK`
- `ELF_MALFORMED_MATRIX_OK`

### Remaining limitations

This remains an early kernel-managed runtime. WAITPID is polling/nonblocking; there is no scheduler sleep/wakeup, filesystem-backed executable loading, ET_DYN/PIE, dynamic linker, relocations, shared libraries, TLS, signals, or libc/POSIX compatibility. User pointers passed to future syscalls will require explicit validation and copying.
