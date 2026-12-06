#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/vfs.h>
#include <asteroid/heap.h>
#include <asteroid/persistfs.h>

#define TAR_BLOCK 512U
#define TAR_MAX_FILE_SIZE 4000U /* Fallback heap allocation limit. */
#define TAR_MAX_MAPPED_FILE_SIZE (32U * 1024U * 1024U)

typedef struct {
    char name[100];
    char mode[8], uid[8], gid[8], size[12], mtime[12], checksum[8];
    char typeflag;
    char linkname[100];
    char magic[6], version[2], uname[32], gname[32], devmajor[8], devminor[8];
    char prefix[155];
    char padding[12];
} tar_header_t;

_Static_assert(sizeof(tar_header_t) == TAR_BLOCK, "ustar header must be 512 bytes");

typedef struct {
    char path[ASTEROID_VFS_PATH_MAX];
    asteroid_vfs_type_t type;
    const uint8_t *data;
    uint64_t size;
    bool owns_data;
} vfs_node_t;

static vfs_node_t nodes[ASTEROID_VFS_MAX_NODES];
static size_t node_count;
static bool mounted;
static uint32_t mount_error;
/* Bounded scratch storage for the single-CPU, interrupt-gated VFS list path. */
static asteroid_persistfs_dirent_t persistent_list_scratch[ASTEROID_PERSISTFS_MAX_FILES];

static bool text_equal(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == '\0' && *b == '\0';
}

static size_t text_length(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static bool parse_octal(const char *field, size_t length, uint64_t *value) {
    uint64_t result = 0;
    bool any = false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (c == '\0' || c == ' ') break;
        if (c < '0' || c > '7') return false;
        if (result > (UINT64_MAX - (uint64_t)(c - '0')) / 8U) return false;
        result = result * 8U + (uint64_t)(c - '0');
        any = true;
    }
    *value = any ? result : 0;
    return true;
}

static bool valid_path(const char *path) {
    if (path == NULL || path[0] != '/') return false;
    size_t n = text_length(path);
    if (n == 0 || n >= ASTEROID_VFS_PATH_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        if (path[i] == '\\' || (path[i] == '.' && i + 1 < n && path[i + 1] == '.' &&
            (i == 0 || path[i - 1] == '/') &&
            (i + 2 == n || path[i + 2] == '/'))) return false;
    }
    return true;
}

static int find_node(const char *path) {
    for (size_t i = 0; i < node_count; i++)
        if (text_equal(nodes[i].path, path)) return (int)i;
    return -1;
}

static bool add_node(const char *path, asteroid_vfs_type_t type,
                     const uint8_t *data, uint64_t size, bool owns_data) {
    int existing = find_node(path);
    if (existing >= 0) {
        vfs_node_t *node = &nodes[(size_t)existing];
        if (node->type != type) return false;
        if (type == ASTEROID_VFS_REGULAR) return false;
        return true;
    }
    if (node_count >= ASTEROID_VFS_MAX_NODES) return false;
    size_t n = text_length(path);
    if (n >= sizeof(nodes[0].path)) return false;
    for (size_t i = 0; i <= n; i++) nodes[node_count].path[i] = path[i];
    nodes[node_count].type = type;
    nodes[node_count].data = data;
    nodes[node_count].size = size;
    nodes[node_count].owns_data = owns_data;
    node_count++;
    return true;
}

static bool data_path_to_persistfs(const char *path, char out[ASTEROID_PERSISTFS_PATH_MAX]) {
    if (path == NULL || out == NULL) return false;
    size_t n = text_length(path);
    if (n <= 6U || n - 5U >= ASTEROID_PERSISTFS_PATH_MAX ||
        path[0] != '/' || path[1] != 'd' || path[2] != 'a' ||
        path[3] != 't' || path[4] != 'a' || path[5] != '/') return false;
    /* ASTFS is deliberately flat: one filename directly below /data. */
    for (size_t i = 6U; i < n; i++) if (path[i] == '/') return false;
    out[0] = '/';
    for (size_t i = 6U; i < n; i++) out[i - 5U] = path[i];
    out[n - 5U] = '\0';
    return true;
}

static bool add_parent_directories(const char *path) {
    char parent[ASTEROID_VFS_PATH_MAX];
    size_t n = text_length(path);
    for (size_t i = 0; i <= n; i++) parent[i] = path[i];
    for (size_t i = 1; i < n; i++) {
        if (parent[i] != '/') continue;
        char saved = parent[i];
        parent[i] = '\0';
        bool ok = add_node(parent, ASTEROID_VFS_DIRECTORY, NULL, 0, false);
        parent[i] = saved;
        if (!ok) return false;
    }
    return true;
}

static bool zero_block(const uint8_t *block) {
    for (size_t i = 0; i < TAR_BLOCK; i++) if (block[i] != 0) return false;
    return true;
}

static bool header_checksum_valid(const tar_header_t *header) {
    uint64_t expected = 0;
    if (!parse_octal(header->checksum, sizeof(header->checksum), &expected)) return false;
    const uint8_t *bytes = (const uint8_t *)header;
    uint64_t sum = 0;
    for (size_t i = 0; i < TAR_BLOCK; i++)
        sum += (i >= 148 && i < 156) ? (uint8_t)' ' : bytes[i];
    return sum == expected;
}

static void clear_mount_nodes(void) {
    for (size_t i = 0; i < node_count; i++) {
        if (nodes[i].type == ASTEROID_VFS_REGULAR && nodes[i].owns_data &&
            nodes[i].data != NULL)
            (void)asteroid_kfree((void *)nodes[i].data);
        nodes[i].data = NULL;
        nodes[i].size = 0;
        nodes[i].path[0] = '\0';
    }
    node_count = 0;
    mounted = false;
}

uint32_t asteroid_vfs_mount_error(void) { return mount_error; }

bool asteroid_vfs_mount_tar(asteroid_block_device_t *device) {
    mount_error = 0;
    if (mounted || device == NULL || device->read_sectors == NULL ||
        device->sector_size != TAR_BLOCK || device->sector_count == 0) return false;
    clear_mount_nodes();
    if (!add_node("/", ASTEROID_VFS_DIRECTORY, NULL, 0, false)) { mount_error = 1; return false; }

    uint64_t sector = 0;
    uint8_t sector_buffer[TAR_BLOCK];
    bool terminated = false;
    while (sector < device->sector_count) {
        if (!device->read_sectors(device, sector, 1, sector_buffer)) { mount_error = 2; goto fail; }
        if (zero_block(sector_buffer)) { terminated = true; break; }
        tar_header_t header;
        for (size_t i = 0; i < sizeof(header); i++)
            ((uint8_t *)&header)[i] = sector_buffer[i];
        if (!header_checksum_valid(&header)) { mount_error = 3; goto fail; }
        if (
            !(header.magic[0] == 'u' && header.magic[1] == 's' &&
              header.magic[2] == 't' && header.magic[3] == 'a' &&
              header.magic[4] == 'r')) { mount_error = 4; goto fail; }
        uint64_t file_size = 0;
        bool mapped_source = device->read_only_mapping != NULL &&
            device->read_only_mapping_size != 0U;
        uint64_t file_limit = mapped_source
            ? TAR_MAX_MAPPED_FILE_SIZE : TAR_MAX_FILE_SIZE;
        if (!parse_octal(header.size, sizeof(header.size), &file_size) ||
            file_size > file_limit) { mount_error = 5; goto fail; }

        char path[ASTEROID_VFS_PATH_MAX];
        char combined[ASTEROID_VFS_PATH_MAX];
        size_t prefix_len = 0;
        while (prefix_len < sizeof(header.prefix) && header.prefix[prefix_len]) prefix_len++;
        size_t name_len = 0;
        while (name_len < sizeof(header.name) && header.name[name_len]) name_len++;
        if (name_len == 0) { mount_error = 6; goto fail; }
        size_t out = 0;
        if (prefix_len) {
            if (prefix_len + 1U + name_len >= sizeof(combined)) goto fail;
            for (size_t i = 0; i < prefix_len; i++) combined[out++] = header.prefix[i];
            combined[out++] = '/';
        }
        for (size_t i = 0; i < name_len; i++) combined[out++] = header.name[i];
        combined[out] = '\0';
        size_t start = 0;
        while (start < out && combined[start] == '/') start++;
        if (start == out) goto fail;
        path[0] = '/';
        size_t path_len = 1;
        for (size_t i = start; i < out; i++) path[path_len++] = combined[i];
        if (path_len > 1 && path[path_len - 1U] == '/') path_len--;
        if (path_len >= sizeof(path)) goto fail;
        path[path_len] = '\0';
        if (!valid_path(path)) { mount_error = 7; goto fail; }

        uint64_t data_sector = sector + 1U;
        uint64_t data_sectors = (file_size + TAR_BLOCK - 1U) / TAR_BLOCK;
        if (data_sector > device->sector_count ||
            data_sectors > device->sector_count - data_sector) { mount_error = 8; goto fail; }
        asteroid_vfs_type_t type;
        if (header.typeflag == '5') type = ASTEROID_VFS_DIRECTORY;
        else if (header.typeflag == '\0' || header.typeflag == '0') type = ASTEROID_VFS_REGULAR;
        else { mount_error = 9; goto fail; }
        uint8_t *data = NULL;
        bool owns_data = false;
        if (type == ASTEROID_VFS_REGULAR && file_size != 0) {
            if (mapped_source) {
                if (data_sector > UINT64_MAX / TAR_BLOCK) {
                    mount_error = 8; goto fail;
                }
                uint64_t byte_offset = data_sector * TAR_BLOCK;
                if (byte_offset > device->read_only_mapping_size ||
                    file_size > (uint64_t)device->read_only_mapping_size - byte_offset) {
                    mount_error = 8; goto fail;
                }
                data = (uint8_t *)(device->read_only_mapping + (size_t)byte_offset);
            } else {
                data = (uint8_t *)asteroid_kmalloc((size_t)file_size);
                if (data == NULL) { mount_error = 10; goto fail; }
                owns_data = true;
                uint64_t remaining = file_size;
                size_t copied = 0;
                for (uint64_t s = 0; s < data_sectors; s++) {
                    if (!device->read_sectors(device, data_sector + s, 1, sector_buffer)) {
                        (void)asteroid_kfree(data);
                        mount_error = 11; goto fail;
                    }
                    size_t chunk = remaining < TAR_BLOCK ? (size_t)remaining : TAR_BLOCK;
                    for (size_t b = 0; b < chunk; b++) data[copied + b] = sector_buffer[b];
                    copied += chunk;
                    remaining -= chunk;
                }
            }
        }
        if (!add_parent_directories(path) ||
            !add_node(path, type, data, file_size, owns_data)) {
            if (owns_data && data != NULL) (void)asteroid_kfree(data);
            mount_error = 12; goto fail;
        }
        sector = data_sector + data_sectors;
    }
    if (!terminated) { mount_error = 13; goto fail; }
    if (!add_node("/data", ASTEROID_VFS_DIRECTORY, NULL, 0, false)) {
        mount_error = 14;
        goto fail;
    }
    mounted = true;
    return true;

fail:
    clear_mount_nodes();
    return false;
}

bool asteroid_vfs_is_mounted(void) { return mounted; }

bool asteroid_vfs_stat(const char *path, asteroid_vfs_stat_t *status) {
    if (!mounted || status == NULL || !valid_path(path)) return false;
    if (text_equal(path, "/data")) {
        status->type = ASTEROID_VFS_DIRECTORY;
        status->size = 0;
        return true;
    }
    char persistent_path[ASTEROID_PERSISTFS_PATH_MAX];
    if (data_path_to_persistfs(path, persistent_path)) {
        uint32_t size = 0;
        if (!asteroid_persistfs_stat(persistent_path, &size)) return false;
        status->type = ASTEROID_VFS_REGULAR;
        status->size = size;
        return true;
    }
    int index = find_node(path);
    if (index < 0) return false;
    status->type = nodes[(size_t)index].type;
    status->size = nodes[(size_t)index].size;
    return true;
}

bool asteroid_vfs_read(const char *path, uint64_t offset, void *buffer,
                       size_t length, size_t *read_out) {
    if (read_out != NULL) *read_out = 0;
    if (!mounted || buffer == NULL || !valid_path(path)) return false;
    char persistent_path[ASTEROID_PERSISTFS_PATH_MAX];
    if (data_path_to_persistfs(path, persistent_path))
        return asteroid_persistfs_read(persistent_path, offset, buffer, length, read_out);
    int index = find_node(path);
    if (index < 0 || nodes[(size_t)index].type != ASTEROID_VFS_REGULAR) return false;
    vfs_node_t *node = &nodes[(size_t)index];
    if (offset > node->size) return false;
    uint64_t available = node->size - offset;
    size_t count = available < length ? (size_t)available : length;
    for (size_t i = 0; i < count; i++) ((uint8_t *)buffer)[i] = node->data[offset + i];
    if (read_out != NULL) *read_out = count;
    return true;
}

bool asteroid_vfs_write(const char *path, const void *buffer, size_t length) {
    if (!mounted || !valid_path(path) || (buffer == NULL && length != 0)) return false;
    char persistent_path[ASTEROID_PERSISTFS_PATH_MAX];
    if (!data_path_to_persistfs(path, persistent_path)) return false;
    return asteroid_persistfs_write(persistent_path, buffer, length);
}

bool asteroid_vfs_delete(const char *path) {
    if (!mounted || !valid_path(path)) return false;
    char persistent_path[ASTEROID_PERSISTFS_PATH_MAX];
    if (!data_path_to_persistfs(path, persistent_path)) return false;
    return asteroid_persistfs_delete(persistent_path);
}

bool asteroid_vfs_read_all(const char *path, void *buffer,
                           size_t capacity, size_t *read_out) {
    asteroid_vfs_stat_t status;
    if (!asteroid_vfs_stat(path, &status) || status.type != ASTEROID_VFS_REGULAR ||
        status.size > capacity) return false;
    return asteroid_vfs_read(path, 0, buffer, (size_t)status.size, read_out);
}

size_t asteroid_vfs_list(const char *path, asteroid_vfs_dirent_t *entries,
                         size_t capacity) {
    if (!mounted || entries == NULL || capacity == 0 || !valid_path(path)) return 0;
    if (text_equal(path, "/data")) {
        size_t stored_count = asteroid_persistfs_list(
            persistent_list_scratch, ASTEROID_PERSISTFS_MAX_FILES);
        size_t count = 0;
        for (size_t i = 0; i < stored_count && count < capacity; i++) {
            const char *name = persistent_list_scratch[i].path;
            if (name[0] != '/') continue;
            name++;
            if (*name == '\0') continue;
            bool nested = false;
            for (size_t j = 0; name[j]; j++) if (name[j] == '/') nested = true;
            if (nested) continue;
            size_t n = text_length(name);
            if (n >= sizeof(entries[count].name)) continue;
            for (size_t j = 0; j <= n; j++) entries[count].name[j] = name[j];
            entries[count].type = ASTEROID_VFS_REGULAR;
            entries[count].size = persistent_list_scratch[i].size;
            entries[count].data = NULL;
            count++;
        }
        return count;
    }
    int parent_index = find_node(path);
    if (parent_index < 0 || nodes[(size_t)parent_index].type != ASTEROID_VFS_DIRECTORY) return 0;
    size_t count = 0, parent_len = text_length(path);
    for (size_t i = 0; i < node_count && count < capacity; i++) {
        if (i == (size_t)parent_index) continue;
        const char *candidate = nodes[i].path;
        size_t j = 0;
        if (parent_len == 1U && path[0] == '/') {
            if (candidate[0] != '/' || candidate[1] == '\0') continue;
            j = 1U;
        } else {
            while (j < parent_len && candidate[j] == path[j]) j++;
            if (j != parent_len || candidate[j] != '/') continue;
            j++;
        }
        const char *name = candidate + j;
        if (*name == '\0') continue;
        bool nested = false;
        for (size_t k = 0; name[k]; k++) if (name[k] == '/') { nested = true; break; }
        if (nested) continue;
        size_t n = text_length(name);
        if (n >= sizeof(entries[count].name)) continue;
        for (size_t k = 0; k <= n; k++) entries[count].name[k] = name[k];
        entries[count].type = nodes[i].type;
        entries[count].size = nodes[i].size;
        entries[count].data = nodes[i].data;
        count++;
    }
    return count;
}

bool asteroid_vfs_open_executable(const char *path, const void **data,
                                  size_t *size) {
    if (data == NULL || size == NULL || !valid_path(path)) return false;
    int index = find_node(path);
    if (!mounted || index < 0 || nodes[(size_t)index].type != ASTEROID_VFS_REGULAR ||
        nodes[(size_t)index].size == 0 || nodes[(size_t)index].size > SIZE_MAX)
        return false;
    *data = nodes[(size_t)index].data;
    *size = (size_t)nodes[(size_t)index].size;
    return true;
}
