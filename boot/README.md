# Boot stage

ASTEROID OS uses the Limine boot protocol for its current bootable x86-64 kernel prototype. Limine is the bootloader; it is not the ASTEROID OS kernel.

The repository contains the Limine protocol integration, boot configuration, kernel ELF link, and CI packaging of a bootable ISO. The GitHub Actions Boot Pipeline boots the ISO in QEMU and checks serial self-test markers.

Current boot success does not imply production hardware qualification. See [Project Status](../docs/PROJECT_STATUS.md) and [Build Guide](../docs/BUILD.md) for the current milestone and validation limits.
