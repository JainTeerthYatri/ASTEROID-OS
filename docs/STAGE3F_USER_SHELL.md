# Stage 3F — Initial user-mode shell

## Intended milestone

Stage 3F adds a small freestanding C command interpreter as a normal Ring 3 ELF process. It is loaded from the read-only initramfs through the existing VFS and uses its own process address space and user stack.

## Implemented components

- `tests/user/shell.c`: freestanding shell entry, prompt, line editing, command parser, and built-in commands `help`, `clear`, `uname`, `pid`, `pwd`, `ls`, `cat`, `echo`, and `exit`.
- `tests/user/shell.ld`: compact static ELF64 executable layout.
- New Ring 3 syscall surface for bounded console writes, nonblocking character reads, directory listing, and streaming file output.
- Process-scoped user-memory copy helpers that translate through the current process page tables; syscall code does not dereference untrusted user pointers directly.
- PS/2 set-1 character translation for the initial keyboard input path.
- CI builds and packages `/bin/asteroid-sh.elf` into the initramfs.
- Boot runs a shell self-test against the existing VFS, reaps that test process, then starts the interactive shell as a separate user process.

## Verification markers

- `USER_SHELL_SELF_TEST_OK`
- `USER_SHELL_READY_OK`
- Existing boot and Stage 3A–3E markers remain required in production, divide-error, and invalid-opcode QEMU variants.

## Verification result

The Stage 3F implementation at code commit `c725e58b6e712660a616755a5498779c47821e00` passed the push workflow on the subsequent workflow-only commit `0498b0f3f7e7478b875b28970cfaec8fbfdad71c` (run `47087699595`). Production, divide-error, and invalid-opcode QEMU variants all passed. The production serial log confirmed the shell self-test, shell process launch, and interactive prompt-ready markers. The exception variants correctly halt at their deliberate exception tests before shell startup.

## Current scope limits

This is an initial serial-console shell, not the graphical desktop. Output is sent to the serial console; the framebuffer is not yet a text terminal. The initial PS/2 translation covers the basic US set-1 key map and does not yet implement shift/caps-lock state, extended keys, USB keyboards, or key-repeat policy. The parser is intentionally simple: no quoting, environment expansion, pipelines, redirection, job control, or persistent working directory. The initial `ls` syscall emits up to four entries per call. The VFS remains read-only and inherits Stage 3E's file-size and archive limits.

No persistent disk driver, writable filesystem, graphics compositor, GPU acceleration, or Stage 4 work is included.
