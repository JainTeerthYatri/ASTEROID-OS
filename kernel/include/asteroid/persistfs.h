#ifndef ASTEROID_PERSISTFS_H
#define ASTEROID_PERSISTFS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/block.h>

#define ASTEROID_PERSISTFS_PATH_MAX 48U
#define ASTEROID_PERSISTFS_MAX_FILE_SIZE (64U * 1024U)
#define ASTEROID_PERSISTFS_MAX_FILES 64U

typedef struct {
    char path[ASTEROID_PERSISTFS_PATH_MAX];
    uint32_t size;
} asteroid_persistfs_dirent_t;
bool asteroid_persistfs_format(asteroid_block_device_t *device);
bool asteroid_persistfs_mount(asteroid_block_device_t *device);
bool asteroid_persistfs_write(const char *path, const void *data, size_t size);
bool asteroid_persistfs_stat(const char *path, uint32_t *size_out);
size_t asteroid_persistfs_list(asteroid_persistfs_dirent_t *entries, size_t capacity);
bool asteroid_persistfs_read(const char *path, uint64_t offset,
                             void *buffer, size_t capacity, size_t *read_out);
bool asteroid_persistfs_delete(const char *path);
bool asteroid_persistfs_is_mounted(void);
/* Last metadata-commit failure: 0=none, 1=precondition, 2=table write,
   3=table flush, 4=superblock write, 5=superblock flush. */
uint32_t asteroid_persistfs_last_error(void);
#endif
