#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/block.h>

typedef struct {
    const uint8_t *bytes;
    size_t size;
} ramdisk_context_t;

static ramdisk_context_t ramdisk;

static bool ramdisk_read(asteroid_block_device_t *device,
                         uint64_t first_sector, uint32_t count, void *buffer) {
    if (device == NULL || buffer == NULL || device->context == NULL ||
        device->sector_size != ASTEROID_BLOCK_SECTOR_SIZE) return false;
    if (first_sector > device->sector_count ||
        count > device->sector_count - first_sector) return false;
    uint64_t offset = first_sector * device->sector_size;
    uint64_t length = (uint64_t)count * device->sector_size;
    ramdisk_context_t *context = (ramdisk_context_t *)device->context;
    if (offset > context->size || length > context->size - offset) return false;
    uint8_t *out = (uint8_t *)buffer;
    for (uint64_t i = 0; i < length; i++) out[i] = context->bytes[offset + i];
    return true;
}

bool asteroid_ramdisk_init(asteroid_block_device_t *device,
                           const void *image, size_t image_size) {
    if (device == NULL || image == NULL || image_size == 0 ||
        (image_size % ASTEROID_BLOCK_SECTOR_SIZE) != 0) return false;
    ramdisk.bytes = (const uint8_t *)image;
    ramdisk.size = image_size;
    device->name = "limine-initramfs";
    device->sector_size = ASTEROID_BLOCK_SECTOR_SIZE;
    device->sector_count = image_size / ASTEROID_BLOCK_SECTOR_SIZE;
    device->read_sectors = ramdisk_read;
    device->write_sectors = NULL;
    device->flush = NULL;
    device->context = &ramdisk;
    device->read_only_mapping = ramdisk.bytes;
    device->read_only_mapping_size = image_size;
    return true;
}
