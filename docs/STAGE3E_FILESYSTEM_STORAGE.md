# Stage 3E — Filesystem and storage

## What is implemented

- A read-only ustar initramfs loaded by Limine.
- A VFS with path lookup, file reads/writes, stat, and directory listing.
- A primary-master ATA PIO LBA28 block driver.
- ASTFS, a small persistent file store with checksummed metadata copies and copy-on-write file replacement.
- ASTFS is integrated with the VFS under the persistent data namespace, so kernel and shell code can access persistent files through VFS operations.
- QEMU tests use a dedicated 16 MiB virtual disk. They write data, reboot the same virtual disk, and verify that the data remains.

## Verified CI checks

The Boot Pipeline checks production, divide-error, and invalid-opcode QEMU variants. Important serial markers include:

- `ATA_PIO_BLOCK_DEVICE_OK`
- `PERSISTFS_REBOOT_READ_OK`
- `PERSISTFS_FAILED_REPLACE_ROLLBACK_OK`
- `PERSISTFS_BOUNDS_REPLACE_DELETE_OK`
- `USER_SHELL_PERSISTENT_STORAGE_OK`

The latest audited main-branch Boot Pipeline and CodeQL runs passed. See the GitHub Actions page for the exact run history.

## Limits and safety

ASTFS is an early prototype, not a mature desktop filesystem. It has a flat namespace, a fixed metadata table, limited path/file sizes, and no journaling, permissions, or general POSIX file-handle support.

The ATA driver currently supports only primary-master PIO LBA28. It does not support AHCI, NVMe, USB storage, DMA, hot-plug, or partition discovery.

**Do not use this driver on a disk containing personal data.** If ASTFS cannot mount, the current boot path may attempt to format the disk. The formatter now refuses when any of the first 18 reserved sectors contain non-zero data, protecting common MBR/GPT metadata. This is only a guardrail—not explicit format authorization or reliable physical-disk identification. Both are required before real-hardware disk use.
