#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <asteroid/driver.h>

typedef struct {
    bool used;
    uint32_t generation;
    asteroid_driver_id_t id;
    char name[ASTEROID_DRIVER_NAME_MAX];
    asteroid_driver_class_t driver_class;
    asteroid_driver_state_t state;
    asteroid_driver_resource_t resources[ASTEROID_DRIVER_RESOURCE_MAX];
    uint32_t resource_count;
    asteroid_driver_init_fn initialize;
    asteroid_driver_shutdown_fn shutdown;
    void *context;
    uint64_t start_order;
} driver_entry_t;

static driver_entry_t drivers[ASTEROID_DRIVER_MAX];
static bool manager_initialized;
static uint64_t manager_start_order;

static uint32_t string_length_bounded(const char *text, uint32_t limit) {
    if (text == NULL) return 0U;
    uint32_t length = 0U;
    while (length < limit && text[length] != '\0') ++length;
    return length;
}

static bool valid_name(const char *name, uint32_t *length_out) {
    uint32_t length = string_length_bounded(name, ASTEROID_DRIVER_NAME_MAX);
    if (length == 0U || length >= ASTEROID_DRIVER_NAME_MAX) return false;
    for (uint32_t i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch < 0x21U || ch > 0x7EU) return false;
    }
    if (length_out != NULL) *length_out = length;
    return true;
}

static bool same_name(const char *left, const char *right) {
    if (left == NULL || right == NULL) return false;
    uint32_t i = 0U;
    while (left[i] != '\0' && right[i] != '\0') {
        if (left[i] != right[i]) return false;
        ++i;
    }
    return left[i] == right[i];
}

static void copy_name(char *destination, const char *source, uint32_t length) {
    for (uint32_t i = 0; i < length; ++i) destination[i] = source[i];
    destination[length] = '\0';
}

static bool valid_class(asteroid_driver_class_t driver_class) {
    return driver_class >= ASTEROID_DRIVER_CLASS_PLATFORM &&
           driver_class <= ASTEROID_DRIVER_CLASS_OTHER;
}

static bool valid_resource(const asteroid_driver_resource_t *resource) {
    if (resource == NULL || resource->length == 0U ||
        (resource->flags & ~ASTEROID_DRIVER_RESOURCE_SHARED) != 0U) return false;

    switch (resource->kind) {
        case ASTEROID_DRIVER_RESOURCE_IO_PORT:
            return resource->start <= 0xFFFFU &&
                   resource->length <= 0x10000ULL - resource->start;
        case ASTEROID_DRIVER_RESOURCE_MMIO:
            return resource->start <= UINT64_MAX - resource->length;
        case ASTEROID_DRIVER_RESOURCE_IRQ:
            return resource->length == 1U && resource->start <= 255U &&
                   resource->flags == 0U;
        case ASTEROID_DRIVER_RESOURCE_DMA:
            return resource->length == 1U && resource->start <= 7U &&
                   resource->flags == 0U;
        default:
            return false;
    }
}

static bool ranges_overlap(const asteroid_driver_resource_t *left,
                           const asteroid_driver_resource_t *right) {
    if (left->kind != right->kind) return false;
    if (left->kind == ASTEROID_DRIVER_RESOURCE_IRQ ||
        left->kind == ASTEROID_DRIVER_RESOURCE_DMA)
        return left->start == right->start;
    uint64_t left_end = left->start + left->length;
    uint64_t right_end = right->start + right->length;
    return left->start < right_end && right->start < left_end;
}

static bool compatible_shared_resource(
    const asteroid_driver_resource_t *left,
    const asteroid_driver_resource_t *right) {
    return left->kind == ASTEROID_DRIVER_RESOURCE_IO_PORT &&
           right->kind == ASTEROID_DRIVER_RESOURCE_IO_PORT &&
           (left->flags & ASTEROID_DRIVER_RESOURCE_SHARED) != 0U &&
           (right->flags & ASTEROID_DRIVER_RESOURCE_SHARED) != 0U &&
           left->start == right->start && left->length == right->length;
}

static bool resource_conflicts(const asteroid_driver_resource_t *candidate,
                               const driver_entry_t *existing) {
    for (uint32_t i = 0; i < existing->resource_count; ++i) {
        const asteroid_driver_resource_t *held = &existing->resources[i];
        if (ranges_overlap(candidate, held) &&
            !compatible_shared_resource(candidate, held)) return true;
    }
    return false;
}

static driver_entry_t *find_driver(asteroid_driver_id_t id) {
    if (id == ASTEROID_DRIVER_ID_INVALID) return NULL;
    uint32_t slot_code = id & 0xFFU;
    uint32_t generation = id >> 8;
    if (slot_code == 0U || slot_code > ASTEROID_DRIVER_MAX ||
        generation == 0U) return NULL;
    driver_entry_t *entry = &drivers[slot_code - 1U];
    if (!entry->used || entry->generation != generation || entry->id != id)
        return NULL;
    return entry;
}

bool asteroid_driver_manager_init(void) {
    if (manager_initialized) return false;
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i) {
        drivers[i].used = false;
        drivers[i].generation = 0U;
        drivers[i].id = ASTEROID_DRIVER_ID_INVALID;
        drivers[i].name[0] = '\0';
        drivers[i].driver_class = ASTEROID_DRIVER_CLASS_OTHER;
        drivers[i].state = ASTEROID_DRIVER_STATE_EMPTY;
        drivers[i].resource_count = 0U;
        drivers[i].initialize = NULL;
        drivers[i].shutdown = NULL;
        drivers[i].context = NULL;
        drivers[i].start_order = 0U;
    }
    manager_start_order = 0U;
    manager_initialized = true;
    return true;
}

bool asteroid_driver_register(const asteroid_driver_descriptor_t *descriptor,
                              asteroid_driver_id_t *driver_id) {
    uint32_t name_length;
    if (!manager_initialized || descriptor == NULL || driver_id == NULL ||
        !valid_name(descriptor->name, &name_length) ||
        !valid_class(descriptor->driver_class) ||
        descriptor->initialize == NULL ||
        descriptor->resource_count > ASTEROID_DRIVER_RESOURCE_MAX ||
        (descriptor->resource_count != 0U && descriptor->resources == NULL))
        return false;

    for (uint32_t i = 0; i < descriptor->resource_count; ++i) {
        if (!valid_resource(&descriptor->resources[i])) return false;
        for (uint32_t j = i + 1U; j < descriptor->resource_count; ++j) {
            if (ranges_overlap(&descriptor->resources[i],
                               &descriptor->resources[j]) &&
                !compatible_shared_resource(&descriptor->resources[i],
                                            &descriptor->resources[j]))
                return false;
        }
    }

    driver_entry_t *free_entry = NULL;
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i) {
        driver_entry_t *entry = &drivers[i];
        if (!entry->used) {
            if (free_entry == NULL) free_entry = entry;
            continue;
        }
        if (same_name(entry->name, descriptor->name)) return false;
        for (uint32_t j = 0; j < descriptor->resource_count; ++j)
            if (resource_conflicts(&descriptor->resources[j], entry))
                return false;
    }
    if (free_entry == NULL) return false;

    uint32_t slot = (uint32_t)(free_entry - drivers);
    uint32_t generation = (free_entry->generation + 1U) & 0x00FFFFFFU;
    if (generation == 0U) generation = 1U;
    free_entry->generation = generation;
    free_entry->id = (generation << 8) | (slot + 1U);
    free_entry->used = true;
    copy_name(free_entry->name, descriptor->name, name_length);
    free_entry->driver_class = descriptor->driver_class;
    free_entry->state = ASTEROID_DRIVER_STATE_REGISTERED;
    free_entry->resource_count = descriptor->resource_count;
    for (uint32_t i = 0; i < descriptor->resource_count; ++i)
        free_entry->resources[i] = descriptor->resources[i];
    free_entry->initialize = descriptor->initialize;
    free_entry->shutdown = descriptor->shutdown;
    free_entry->context = descriptor->context;
    *driver_id = free_entry->id;
    return true;
}

bool asteroid_driver_start(asteroid_driver_id_t driver_id) {
    driver_entry_t *entry = find_driver(driver_id);
    if (entry == NULL ||
        (entry->state != ASTEROID_DRIVER_STATE_REGISTERED &&
         entry->state != ASTEROID_DRIVER_STATE_STOPPED)) return false;
    if (!entry->initialize(entry->context)) {
        /* Shutdown callbacks must tolerate partial initialization and undo
           resources acquired before initialize reported failure. */
        if (entry->shutdown != NULL) entry->shutdown(entry->context);
        entry->state = ASTEROID_DRIVER_STATE_FAILED;
        return false;
    }
    entry->state = ASTEROID_DRIVER_STATE_RUNNING;
    /* Successful-start order is distinct from registry slot order: callers
       may start registered drivers in any sequence. */
    if (manager_start_order == UINT64_MAX) {
        driver_entry_t *ordered[ASTEROID_DRIVER_MAX];
        uint32_t count = 0U;
        for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i) {
            if (!drivers[i].used ||
                drivers[i].state != ASTEROID_DRIVER_STATE_RUNNING) continue;
            uint32_t pos = count;
            while (pos > 0U &&
                   ordered[pos - 1U]->start_order > drivers[i].start_order) {
                ordered[pos] = ordered[pos - 1U];
                --pos;
            }
            ordered[pos] = &drivers[i];
            ++count;
        }
        for (uint32_t i = 0; i < count; ++i)
            ordered[i]->start_order = (uint64_t)i + 1U;
        manager_start_order = count;
    }
    entry->start_order = ++manager_start_order;
    return true;
}

bool asteroid_driver_stop(asteroid_driver_id_t driver_id) {
    driver_entry_t *entry = find_driver(driver_id);
    if (entry == NULL || entry->state != ASTEROID_DRIVER_STATE_RUNNING)
        return false;
    if (entry->shutdown != NULL) entry->shutdown(entry->context);
    entry->state = ASTEROID_DRIVER_STATE_STOPPED;
    entry->start_order = 0U;
    return true;
}

bool asteroid_driver_unregister(asteroid_driver_id_t driver_id) {
    driver_entry_t *entry = find_driver(driver_id);
    if (entry == NULL || entry->state == ASTEROID_DRIVER_STATE_REMOVED)
        return false;
    if (entry->state == ASTEROID_DRIVER_STATE_RUNNING &&
        !asteroid_driver_stop(driver_id)) return false;
    entry->used = false;
    entry->id = ASTEROID_DRIVER_ID_INVALID;
    entry->name[0] = '\0';
    entry->resource_count = 0U;
    entry->initialize = NULL;
    entry->shutdown = NULL;
    entry->context = NULL;
    entry->start_order = 0U;
    entry->state = ASTEROID_DRIVER_STATE_REMOVED;
    return true;
}

bool asteroid_driver_get_info(asteroid_driver_id_t driver_id,
                              asteroid_driver_info_t *info) {
    driver_entry_t *entry = find_driver(driver_id);
    if (entry == NULL || info == NULL) return false;
    info->id = entry->id;
    copy_name(info->name, entry->name,
              string_length_bounded(entry->name, ASTEROID_DRIVER_NAME_MAX));
    info->driver_class = entry->driver_class;
    info->state = entry->state;
    info->resource_count = entry->resource_count;
    return true;
}

void asteroid_driver_shutdown_all(void) {
    if (!manager_initialized) return;
    /* Select the newest successful start each time. Stopping it removes it
       from the candidate set, preserving true reverse-start order without
       relying on registration slots or a second mutable ordering array. */
    for (;;) {
        driver_entry_t *newest = NULL;
        for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i) {
            driver_entry_t *entry = &drivers[i];
            if (!entry->used || entry->state != ASTEROID_DRIVER_STATE_RUNNING)
                continue;
            if (newest == NULL || entry->start_order > newest->start_order)
                newest = entry;
        }
        if (newest == NULL) break;
        (void)asteroid_driver_stop(newest->id);
    }
}

uint32_t asteroid_driver_count(void) {
    if (!manager_initialized) return 0U;
    uint32_t count = 0U;
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i)
        if (drivers[i].used) ++count;
    return count;
}

uint32_t asteroid_driver_running_count(void) {
    if (!manager_initialized) return 0U;
    uint32_t count = 0U;
    for (uint32_t i = 0; i < ASTEROID_DRIVER_MAX; ++i)
        if (drivers[i].used &&
            drivers[i].state == ASTEROID_DRIVER_STATE_RUNNING) ++count;
    return count;
}
