# Stage 3E — Filesystem and storage foundation

## Implemented scope

- A small sector-oriented block-device interface with 512-byte sectors.
- A read-only RAM block device backed by the initramfs module supplied by Limine.
- A bounded POSIX ustar reader with header checksum validation, octal size parsing, file bounds checks, path validation, supported regular-file/directory entries, and rollback of allocated buffers when mounting fails.
- A compact VFS namespace with absolute-path lookup, stat, bounded reads, read-all, and directory listing.
- Static ELF64 executable launch directly from a VFS path. The ELF loader copies executable pages into the process address space before the initramfs-backed file remains available for other reads.
- The boot configuration loads `/boot/initramfs.tar`; CI builds a test ELF, packages it and the release files into a ustar archive, and attaches the archive to all QEMU variants.

## Validation markers

- `RAMDISK_BLOCK_DEVICE_OK`
- `VFS_MOUNT_READ_STAT_OK`
- `VFS_DIRECTORY_LIST_OK`
- `VFS_ELF_EXECUTION_OK`

CI checks production, divide-by-zero, and invalid-opcode QEMU boots and requires each marker in each serial log.

## Verified result

The final push run and pull-request run both passed on commit
`cfcfc1665b385556d567b13a188f6e09caa4e5a5`. Each run passed all three QEMU variants, and each marker above appeared in all four matching serial-log checks (including the workflow's marker scan). The production kernel and the two exception-test kernels all built and linked successfully.

## Current limitations

This is the first read-only storage milestone, not a general-purpose disk stack. The current backend is a boot-time RAM disk supplied by Limine. There is no ATA/AHCI/NVMe driver, persistent writable filesystem, journaling, permissions/ownership model, symlinks, mount namespace, concurrent file handles, or filesystem cache. The archive parser accepts ustar regular files and directories; unsupported tar entry types are rejected. The VFS has fixed node/path limits and is intended as a small kernel foundation.

The executable loader currently accepts the existing static ELF64 ET_EXEC format only. Dynamic linking, PIE/ET_DYN, relocations, shared libraries, TLS, and libc/POSIX compatibility remain out of scope.
