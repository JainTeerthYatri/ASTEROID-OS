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
- Reaping releases the private address space and owned user pages, returns the process kernel stack to the heap, and makes the process-table slot reusable. PIDs remain monotonic and are not reused.
- QEMU tests reap kernel and Ring 3 processes, then perform twelve create/execute/exit/reap cycles while checking that the process count returns to the bootstrap process and PMM free-page count is restored.

## Deliberate limits

This is a small bring-up interface, not an ELF loader. User images are currently limited to one 4 KiB code page and one 4 KiB stack page. There is no filesystem-backed executable loading, general argument/environment setup, dynamic memory allocation, or full user ABI yet. Those belong to later milestones.

## Validation markers

- `RING3_PROCESS_SPACES_READY_OK`
- `RING3_PROCESS_EXECUTION_OK`
- `PROCESS_REAP_KERNEL_OK`
- `RING3_PROCESS_REAP_OK`
- `PROCESS_REUSE_STRESS_OK`

The test starts two processes with identical virtual code/stack addresses, distinct private page-table roots, and verifies both terminate through the user EXIT syscall with exit code zero.
