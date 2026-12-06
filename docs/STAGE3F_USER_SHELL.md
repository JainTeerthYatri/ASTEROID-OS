# Stage 3F — User-mode shell

**Document status (4 December 2026):** Historical record of the initial user-mode shell milestone. The serial shell remains the current shell capability; it is not a graphical desktop. Current project stage and validation are tracked in [Project Status](PROJECT_STATUS.md) and [Roadmap](ROADMAP.md).

## What is implemented

- A freestanding C command shell running as a normal Ring 3 ELF process.
- The shell is loaded from the initramfs and runs with its own process address space and user stack.
- Commands include `help`, `clear`, `uname`, `pid`, `pwd`, `ls`, `cat`, `echo`, and `exit`.
- Keyboard input uses the initial PS/2 set-1 path.
- User-mode syscalls provide bounded console input/output, directory listing, and file access through the VFS.
- The VFS exposes persistent ASTFS data, with storage guards and persistence checks in the boot tests.

## Verified CI checks

The Boot Pipeline checks production, divide-error, and invalid-opcode QEMU variants. Relevant markers include:

- `USER_SHELL_SELF_TEST_OK`
- `USER_SHELL_READY_OK`
- `USER_SHELL_PERSISTENT_STORAGE_OK`
- `USER_SHELL_PERSISTENT_STORAGE_GUARDS_OK`

For current validation, inspect the exact workflow run attached to the commit on `management-asteroid-os`. Historical references to `main` do not establish the current management-branch CI status.

## What is not included yet

This is a serial-console shell, not a graphical desktop. It does not yet provide a framebuffer terminal, USB keyboard support, shell quoting, variables, pipes, redirection, job control, or a persistent working directory.

The graphical desktop, GPU acceleration, gaming layer, and AI platform are future milestones.
