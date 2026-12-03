#ifndef ASTEROID_BLOCK_H
#define ASTEROID_BLOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ASTEROID_BLOCK_SECTOR_SIZE 512U

typedef struct asteroid_block_device {
    const char *name;
    uint64_t sector_count;
    uint32_t sector_size;
    bool (*read_sectors)(struct asteroid_block_device *device,
                         uint64_t first_sector, uint32_t count, void *buffer);
    void *context;
} asteroid_block_device_t;

bool asteroid_ramdisk_init(asteroid_block_device_t *device,
                           const void *image, size_t image_size);

#endif
