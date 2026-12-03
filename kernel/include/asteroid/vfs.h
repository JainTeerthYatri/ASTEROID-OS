#ifndef ASTEROID_VFS_H
#define ASTEROID_VFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/block.h>

#define ASTEROID_VFS_PATH_MAX 256U
#define ASTEROID_VFS_NAME_MAX 128U
#define ASTEROID_VFS_MAX_NODES 128U

typedef enum {
    ASTEROID_VFS_DIRECTORY = 1,
    ASTEROID_VFS_REGULAR = 2
} asteroid_vfs_type_t;

typedef struct {
    asteroid_vfs_type_t type;
    uint64_t size;
} asteroid_vfs_stat_t;

typedef struct {
    char name[ASTEROID_VFS_NAME_MAX];
    asteroid_vfs_type_t type;
    const uint8_t *data;
    uint64_t size;
} asteroid_vfs_dirent_t;

bool asteroid_vfs_mount_tar(asteroid_block_device_t *device);
uint32_t asteroid_vfs_mount_error(void);
bool asteroid_vfs_is_mounted(void);
bool asteroid_vfs_stat(const char *path, asteroid_vfs_stat_t *status);
bool asteroid_vfs_read(const char *path, uint64_t offset,
                       void *buffer, size_t length, size_t *read_out);
bool asteroid_vfs_write(const char *path, const void *buffer, size_t length);
bool asteroid_vfs_delete(const char *path);
bool asteroid_vfs_read_all(const char *path, void *buffer,
                           size_t capacity, size_t *read_out);
size_t asteroid_vfs_list(const char *path, asteroid_vfs_dirent_t *entries,
                         size_t capacity);
bool asteroid_vfs_open_executable(const char *path, const void **data,
                                  size_t *size);

#endif
