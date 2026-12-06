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
    bool (*read_sectors)(struct asteroid_block_device *, uint64_t, uint32_t, void *);
    bool (*write_sectors)(struct asteroid_block_device *, uint64_t, uint32_t, const void *);
    bool (*flush)(struct asteroid_block_device *);
    void *context;
    const uint8_t *read_only_mapping;
    size_t read_only_mapping_size;
} asteroid_block_device_t;
bool asteroid_ramdisk_init(asteroid_block_device_t *, const void *, size_t);
bool asteroid_ata_primary_master_init(asteroid_block_device_t *);
void asteroid_ata_primary_master_shutdown(asteroid_block_device_t *);
#endif
