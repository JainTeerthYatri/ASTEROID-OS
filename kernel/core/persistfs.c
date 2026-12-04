#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <asteroid/block.h>
#include <asteroid/persistfs.h>

#define ASTFS_VERSION 1U
#define ASTFS_TABLE_A_LBA 1U
#define ASTFS_TABLE_B_LBA 9U
#define ASTFS_TABLE_SECTORS 8U
#define ASTFS_SUPER_A_LBA 0U
#define ASTFS_SUPER_B_LBA 17U
#define ASTFS_DATA_LBA 18U
#define ASTFS_MAX_FILES 64U
#define ASTFS_PATH_MAX ASTEROID_PERSISTFS_PATH_MAX
#define ASTFS_MAX_FILE_SIZE ASTEROID_PERSISTFS_MAX_FILE_SIZE
#define ASTFS_MAGIC 0x534654534F525453ULL

typedef struct {
    uint8_t used;
    uint8_t reserved[3];
    char path[ASTFS_PATH_MAX];
    uint32_t first_sector;
    uint32_t sector_count;
    uint32_t size;
} __attribute__((packed)) astfs_entry_t;
_Static_assert(sizeof(astfs_entry_t) == 64U, "ASTFS entry size");
typedef struct {
    uint64_t magic;
    uint32_t version;
    uint32_t sector_size;
    uint32_t total_sectors;
    uint32_t data_start;
    uint32_t table_checksum;
    uint32_t generation;
    uint32_t table_lba;
    uint32_t reserved[119];
} __attribute__((packed)) astfs_super_t;
_Static_assert(sizeof(astfs_super_t) == 512U, "ASTFS superblock size");

static asteroid_block_device_t *disk;
static astfs_entry_t entries[ASTFS_MAX_FILES];
static astfs_entry_t candidate_a[ASTFS_MAX_FILES];
static astfs_entry_t candidate_b[ASTFS_MAX_FILES];
static uint8_t metadata_table[ASTFS_TABLE_SECTORS * ASTEROID_BLOCK_SECTOR_SIZE];
static bool mounted;
static uint32_t active_copy;
static uint32_t active_generation;
static uint32_t last_persist_error;

static void zero_bytes(void *memory, size_t size) {
    uint8_t *p = (uint8_t *)memory;
    for (size_t i = 0; i < size; i++) p[i] = 0;
}
static void copy_bytes(void *destination, const void *source, size_t size) {
    uint8_t *d = (uint8_t *)destination;
    const uint8_t *s = (const uint8_t *)source;
    for (size_t i = 0; i < size; i++) d[i] = s[i];
}
static bool same_text(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) i++;
    return a[i] == 0 && b[i] == 0;
}
static size_t text_length(const char *s) {
    size_t n = 0; while (s[n]) n++; return n;
}
static bool valid_path(const char *path) {
    if (path == NULL || path[0] != '/') return false;
    size_t n = text_length(path);
    if (n < 2U || n >= ASTFS_PATH_MAX || path[n - 1U] == '/') return false;
    for (size_t i = 0; i < n; i++) {
        if (path[i] == '\\' || path[i] == ' ' || path[i] == ':' ||
            path[i] == '\n' || path[i] == '\r') return false;
        if (path[i] == '.' && (i == 1U || path[i - 1U] == '/') &&
            (path[i + 1U] == '.' || path[i + 1U] == '/' || path[i + 1U] == 0))
            return false;
    }
    return true;
}
static uint32_t checksum(const void *data, size_t size) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t hash = 2166136261U;
    for (size_t i = 0; i < size; i++) { hash ^= p[i]; hash *= 16777619U; }
    return hash;
}
static int find_entry(const char *path) {
    for (size_t i = 0; i < ASTFS_MAX_FILES; i++)
        if (entries[i].used && same_text(entries[i].path, path)) return (int)i;
    return -1;
}
static bool persist_table(void) {
    astfs_super_t super;
    last_persist_error = 0U;
    if (disk == NULL || disk->write_sectors == NULL || disk->flush == NULL ||
        active_generation == UINT32_MAX) {
        last_persist_error = 1U;
        return false;
    }
    uint32_t target = active_copy ^ 1U;
    uint32_t table_lba = target == 0U ? ASTFS_TABLE_A_LBA : ASTFS_TABLE_B_LBA;
    uint32_t super_lba = target == 0U ? ASTFS_SUPER_A_LBA : ASTFS_SUPER_B_LBA;
    copy_bytes(metadata_table, entries, sizeof(entries));
    /* Write and flush the inactive metadata copy before publishing its
       superblock. The previously committed copy remains mountable on failure. */
    if (!disk->write_sectors(disk, table_lba, ASTFS_TABLE_SECTORS, metadata_table)) {
        last_persist_error = 2U;
        return false;
    }
    if (!disk->flush(disk)) {
        last_persist_error = 3U;
        return false;
    }
    zero_bytes(&super, sizeof(super));
    super.magic = ASTFS_MAGIC;
    super.version = ASTFS_VERSION;
    super.sector_size = ASTEROID_BLOCK_SECTOR_SIZE;
    super.total_sectors = (uint32_t)disk->sector_count;
    super.data_start = ASTFS_DATA_LBA;
    super.table_checksum = checksum(metadata_table, sizeof(metadata_table));
    super.generation = active_generation + 1U;
    super.table_lba = table_lba;
    if (!disk->write_sectors(disk, super_lba, 1, &super)) {
        last_persist_error = 4U;
        return false;
    }
    if (!disk->flush(disk)) {
        last_persist_error = 5U;
        return false;
    }
    active_copy = target;
    active_generation = super.generation;
    return true;
}
bool asteroid_persistfs_format(asteroid_block_device_t *device) {
    if (device == NULL || device->write_sectors == NULL ||
        device->read_sectors == NULL || device->flush == NULL ||
        device->sector_size != ASTEROID_BLOCK_SECTOR_SIZE ||
        device->sector_count <= ASTFS_DATA_LBA + 8U ||
        device->sector_count > UINT32_MAX) return false;
    disk = device;
    mounted = false;
    last_persist_error = 0U;

    /* Refuse to format a disk whose reserved area contains any data. This
       prevents an automatic format attempt from overwriting an MBR, GPT
       header, or other existing metadata when mount fails. Formatting an
       existing/unknown physical disk is not supported by this prototype. */
    uint8_t sector[ASTEROID_BLOCK_SECTOR_SIZE];
    for (uint64_t lba = 0; lba < ASTFS_DATA_LBA; lba++) {
        if (!disk->read_sectors(disk, lba, 1, sector)) {
            last_persist_error = 10U;
            return false;
        }
        for (size_t i = 0; i < sizeof(sector); i++) {
            if (sector[i] != 0U) {
                last_persist_error = 11U;
                return false;
            }
        }
    }

    zero_bytes(entries, sizeof(entries));
    uint8_t blank[ASTEROID_BLOCK_SECTOR_SIZE] = {0};
    for (uint64_t lba = 0; lba < ASTFS_DATA_LBA; lba++) {
        if (!disk->write_sectors(disk, lba, 1, blank)) {
            last_persist_error = 12U;
            return false;
        }
    }
    if (!disk->flush(disk)) {
        last_persist_error = 13U;
        return false;
    }
    active_copy = 1U;
    active_generation = 0U;
    mounted = true;
    if (!persist_table()) { mounted = false; return false; }
    return true;
}
static bool validate_entries(const astfs_entry_t *candidate) {
    for (size_t i = 0; i < ASTFS_MAX_FILES; i++) {
        const astfs_entry_t *entry = &candidate[i];
        if (!entry->used) continue;
        if (entry->used != 1U || entry->path[ASTFS_PATH_MAX - 1U] != '\0' ||
            !valid_path(entry->path) || entry->size > ASTFS_MAX_FILE_SIZE ||
            entry->sector_count != (entry->size + 511U) / 512U ||
            entry->first_sector < ASTFS_DATA_LBA ||
            entry->first_sector > disk->sector_count ||
            entry->sector_count > disk->sector_count - entry->first_sector)
            return false;
        for (size_t j = i + 1U; j < ASTFS_MAX_FILES; j++) {
            if (!candidate[j].used) continue;
            if (candidate[j].path[ASTFS_PATH_MAX - 1U] != '\0' ||
                same_text(entry->path, candidate[j].path)) return false;
            uint64_t a0 = entry->first_sector;
            uint64_t a1 = a0 + entry->sector_count;
            uint64_t b0 = candidate[j].first_sector;
            uint64_t b1 = b0 + candidate[j].sector_count;
            if (a0 < b1 && b0 < a1) return false;
        }
    }
    return true;
}
static bool read_metadata_copy(uint32_t copy, astfs_super_t *super_out,
                               astfs_entry_t *entries_out) {
    uint32_t super_lba = copy == 0U ? ASTFS_SUPER_A_LBA : ASTFS_SUPER_B_LBA;
    uint32_t expected_table_lba = copy == 0U ? ASTFS_TABLE_A_LBA : ASTFS_TABLE_B_LBA;
    astfs_super_t super;
    if (!disk->read_sectors(disk, super_lba, 1, &super) ||
        super.magic != ASTFS_MAGIC || super.version != ASTFS_VERSION ||
        super.sector_size != ASTEROID_BLOCK_SECTOR_SIZE ||
        super.total_sectors != disk->sector_count ||
        super.data_start != ASTFS_DATA_LBA ||
        super.table_lba != expected_table_lba ||
        !disk->read_sectors(disk, expected_table_lba, ASTFS_TABLE_SECTORS, metadata_table) ||
        checksum(metadata_table, sizeof(metadata_table)) != super.table_checksum) return false;
    copy_bytes(entries_out, metadata_table, sizeof(*entries_out) * ASTFS_MAX_FILES);
    if (!validate_entries(entries_out)) return false;
    *super_out = super;
    return true;
}
bool asteroid_persistfs_mount(asteroid_block_device_t *device) {
    if (device == NULL || device->read_sectors == NULL ||
        device->sector_size != ASTEROID_BLOCK_SECTOR_SIZE ||
        device->sector_count <= ASTFS_DATA_LBA ||
        device->sector_count > UINT32_MAX) return false;
    disk = device;
    mounted = false;
    astfs_super_t super_a, super_b;
    bool valid_a = read_metadata_copy(0U, &super_a, candidate_a);
    bool valid_b = read_metadata_copy(1U, &super_b, candidate_b);
    if (!valid_a && !valid_b) return false;
    if (valid_b && (!valid_a || super_b.generation > super_a.generation)) {
        copy_bytes(entries, candidate_b, sizeof(entries));
        active_copy = 1U;
        active_generation = super_b.generation;
    } else {
        copy_bytes(entries, candidate_a, sizeof(entries));
        active_copy = 0U;
        active_generation = super_a.generation;
    }
    mounted = true;
    return true;
}
static bool extent_free(uint32_t first, uint32_t count, int ignore) {
    for (size_t i = 0; i < ASTFS_MAX_FILES; i++) {
        if (!entries[i].used || (int)i == ignore) continue;
        uint64_t a0 = first, a1 = (uint64_t)first + count;
        uint64_t b0 = entries[i].first_sector;
        uint64_t b1 = b0 + entries[i].sector_count;
        if (a0 < b1 && b0 < a1) return false;
    }
    return true;
}
static bool allocate_extent(uint32_t count, uint32_t *first, int ignore) {
    if (count == 0) { *first = ASTFS_DATA_LBA; return true; }
    if (count > disk->sector_count - ASTFS_DATA_LBA) return false;
    for (uint64_t candidate = ASTFS_DATA_LBA;
         candidate + count <= disk->sector_count; candidate++) {
        if (extent_free((uint32_t)candidate, count, ignore)) {
            *first = (uint32_t)candidate; return true;
        }
    }
    return false;
}
bool asteroid_persistfs_write(const char *path, const void *data, size_t size) {
    if (!mounted || !valid_path(path) || (data == NULL && size != 0) ||
        size > ASTFS_MAX_FILE_SIZE || disk->write_sectors == NULL ||
        disk->flush == NULL) return false;
    int existing = find_entry(path), slot = existing;
    if (slot < 0) {
        for (size_t i = 0; i < ASTFS_MAX_FILES; i++)
            if (!entries[i].used) { slot = (int)i; break; }
    }
    if (slot < 0) return false;
    uint32_t sectors = (uint32_t)((size + 511U) / 512U), first = 0;
    /* Never overwrite a committed file's extents before the new metadata is
       durable; copy-on-write keeps the old version intact on I/O failure. */
    if (!allocate_extent(sectors, &first, -1)) return false;
    const uint8_t *source = (const uint8_t *)data;
    uint8_t sector[ASTEROID_BLOCK_SECTOR_SIZE];
    for (uint32_t i = 0; i < sectors; i++) {
        zero_bytes(sector, sizeof(sector));
        size_t offset = (size_t)i * sizeof(sector);
        size_t chunk = size - offset;
        if (chunk > sizeof(sector)) chunk = sizeof(sector);
        copy_bytes(sector, source + offset, chunk);
        if (!disk->write_sectors(disk, first + i, 1, sector)) return false;
    }
    if (!disk->flush(disk)) return false;
    astfs_entry_t next;
    zero_bytes(&next, sizeof(next));
    next.used = 1U;
    size_t n = text_length(path);
    copy_bytes(next.path, path, n + 1U);
    next.first_sector = first;
    next.sector_count = sectors;
    next.size = (uint32_t)size;
    astfs_entry_t previous = entries[(size_t)slot];
    entries[(size_t)slot] = next;
    if (!persist_table()) {
        /* The metadata commit did not complete. Restore the in-memory view so
           callers continue to observe the last committed file version. */
        entries[(size_t)slot] = previous;
        return false;
    }
    return true;
}
bool asteroid_persistfs_stat(const char *path, uint32_t *size_out) {
    if (!mounted || !valid_path(path) || size_out == NULL) return false;
    int index = find_entry(path);
    if (index < 0) return false;
    *size_out = entries[(size_t)index].size;
    return true;
}

size_t asteroid_persistfs_list(asteroid_persistfs_dirent_t *out, size_t capacity) {
    if (!mounted || out == NULL || capacity == 0) return 0;
    size_t count = 0;
    for (size_t i = 0; i < ASTFS_MAX_FILES && count < capacity; i++) {
        if (!entries[i].used) continue;
        copy_bytes(out[count].path, entries[i].path, sizeof(out[count].path));
        out[count].size = entries[i].size;
        count++;
    }
    return count;
}

bool asteroid_persistfs_read(const char *path, uint64_t offset,
                             void *buffer, size_t capacity, size_t *read_out) {
    if (read_out != NULL) *read_out = 0;
    if (!mounted || !valid_path(path) || (buffer == NULL && capacity != 0))
        return false;
    int index = find_entry(path);
    if (index < 0 || offset > entries[(size_t)index].size) return false;
    astfs_entry_t *entry = &entries[(size_t)index];
    size_t count = (size_t)(entry->size - offset);
    if (count > capacity) count = capacity;
    uint8_t sector[ASTEROID_BLOCK_SECTOR_SIZE];
    uint8_t *out = (uint8_t *)buffer;
    size_t done = 0;
    while (done < count) {
        uint64_t absolute = offset + done;
        uint32_t sector_index = (uint32_t)(absolute / sizeof(sector));
        size_t in_sector = (size_t)(absolute % sizeof(sector));
        if (!disk->read_sectors(disk, entry->first_sector + sector_index, 1, sector))
            return false;
        size_t chunk = sizeof(sector) - in_sector;
        if (chunk > count - done) chunk = count - done;
        copy_bytes(out + done, sector + in_sector, chunk);
        done += chunk;
    }
    if (read_out != NULL) *read_out = done;
    return true;
}
bool asteroid_persistfs_delete(const char *path) {
    if (!mounted || !valid_path(path)) return false;
    int index = find_entry(path);
    if (index < 0) return false;
    astfs_entry_t saved = entries[(size_t)index];
    zero_bytes(&entries[(size_t)index], sizeof(entries[0]));
    if (!persist_table()) { entries[(size_t)index] = saved; return false; }
    return true;
}
bool asteroid_persistfs_is_mounted(void) { return mounted; }
uint32_t asteroid_persistfs_last_error(void) { return last_persist_error; }
