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

## Deliberate limits

This is a small bring-up interface, not an ELF loader. User images are currently limited to one 4 KiB code page and one 4 KiB stack page. There is no filesystem-backed executable loading, general argument/environment setup, dynamic memory allocation, or full user ABI yet. Those belong to later milestones.

## Validation markers

- `RING3_PROCESS_SPACES_READY_OK`
- `RING3_PROCESS_EXECUTION_OK`

The test starts two processes with identical virtual code/stack addresses, distinct private page-table roots, and verifies both terminate through the user EXIT syscall with exit code zero.
