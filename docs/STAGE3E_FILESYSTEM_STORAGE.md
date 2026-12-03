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

## Stage 3E.2 — Persistent writable storage

- Added a bounded ATA PIO LBA28 block driver for the primary-master disk (512-byte sectors, polling I/O, IDENTIFY capacity checks, read/write, and cache flush).
- Kept the Limine initramfs RAM block device explicitly read-only.
- Added ASTFS, a small raw-disk file store with 64 metadata entries, absolute paths up to 47 characters, and files up to 64 KiB.
- Added bounded file read, write, replacement, and delete operations.
- Metadata uses two independently checksummed table/superblock copies with monotonically increasing generations. Updates publish the inactive metadata copy only after its table is flushed.
- File replacement uses copy-on-write extents so a failed write does not overwrite the previously committed file.
- CI attaches a dedicated 16 MiB raw IDE disk, formats/writes on the first boot, then reboots the same disk and verifies the exact payload on the second boot for production, divide-exception, and invalid-opcode variants.
- Verified markers include `ATA_PIO_BLOCK_DEVICE_OK`, `PERSISTFS_FORMAT_WRITE_OK`, `PERSISTFS_REBOOT_READ_OK`, and `PERSISTFS_BOUNDS_REPLACE_DELETE_OK`.

### Stage 3E.2 limitations

This is a deliberately small first persistent-storage implementation, not a mature desktop filesystem. The current driver supports only the primary-master ATA PIO LBA28 path. It does not yet provide AHCI, NVMe, USB mass storage, partition discovery, DMA, or hot-plug. ASTFS currently has a flat file namespace, fixed metadata capacity, no directories, permissions, concurrent mounts, journal, or general-purpose POSIX file-handle API. Its 64 KiB per-file limit and 64-entry table are prototype bounds. Physical-disk support must not be considered production-safe until tested on identified hardware and protected against selecting the wrong disk.

## Current limitations

The boot root VFS remains a read-only ustar initramfs mounted from Limine. ASTFS is a separate persistent data volume and is not yet mounted into the VFS namespace or exposed through general-purpose user-mode file syscalls. The ATA driver is limited to the primary-master PIO LBA28 path; AHCI/NVMe, partition discovery, DMA, USB mass storage, and hot-plug remain out of scope. ASTFS is a prototype flat-file store with fixed metadata capacity and file-size limits; it does not yet provide directories, permissions/ownership, symlinks, concurrent file handles, journaling, or a POSIX filesystem API. The ustar parser accepts regular files and directories; unsupported tar entry types are rejected. The VFS has fixed node/path limits and is intended as a small kernel foundation.

The executable loader currently accepts the existing static ELF64 ET_EXEC format only. Dynamic linking, PIE/ET_DYN, relocations, shared libraries, TLS, and libc/POSIX compatibility remain out of scope.
