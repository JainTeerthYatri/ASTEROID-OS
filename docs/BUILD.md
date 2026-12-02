# Build environment

## Current CI check

The GitHub Actions workflow installs an x86-64 cross compiler and compiles the freestanding C and assembly sources. This is a source-compilation check only; it does not link a kernel image or create a bootable ISO yet.

## Local development

Recommended tools for a later local build environment:

- x86_64-elf GCC cross-compiler and binutils
- NASM
- GNU Make
- QEMU and GDB for virtual-machine testing

The project is being initialized through GitHub's web editor and automated repository actions; installing Git locally is not required for this workflow.

## Next boot milestone

Add the Limine protocol request definitions and entry-point adapter, a linker script, a valid kernel ELF link step, and a reproducible Limine ISO packaging step. Then test the ISO in QEMU before targeting physical hardware.
