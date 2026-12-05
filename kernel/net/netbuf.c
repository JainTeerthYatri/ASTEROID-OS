#include <asteroid/netbuf.h>

typedef struct {
    uint16_t generation;
    uint16_t length;
    bool used;
    uint8_t bytes[ASTEROID_NET_FRAME_MAX];
} asteroid_netbuf_slot_t;

static asteroid_netbuf_slot_t pool[ASTEROID_NETBUF_COUNT];
static bool pool_initialized;

static asteroid_netbuf_slot_t *resolve(asteroid_netbuf_handle_t handle) {
    if (!pool_initialized || handle.slot >= ASTEROID_NETBUF_COUNT ||
        handle.generation == 0U) return 0;
    asteroid_netbuf_slot_t *slot = &pool[handle.slot];
    if (!slot->used || slot->generation != handle.generation) return 0;
    return slot;
}

void asteroid_netbuf_init(void) {
    if (pool_initialized) return;
    for (uint32_t i = 0; i < ASTEROID_NETBUF_COUNT; ++i) {
        pool[i].generation = 1U;
        pool[i].length = 0U;
        pool[i].used = false;
    }
    pool_initialized = true;
}

bool asteroid_netbuf_acquire(asteroid_netbuf_handle_t *handle) {
    if (!pool_initialized || handle == 0) return false;
    for (uint32_t i = 0; i < ASTEROID_NETBUF_COUNT; ++i) {
        if (!pool[i].used) {
            pool[i].used = true;
            pool[i].length = 0U;
            handle->slot = (uint16_t)i;
            handle->generation = pool[i].generation;
            return true;
        }
    }
    return false;
}

bool asteroid_netbuf_data(asteroid_netbuf_handle_t handle,
                          uint8_t **data_out, uint32_t *capacity_out) {
    asteroid_netbuf_slot_t *slot = resolve(handle);
    if (slot == 0 || data_out == 0 || capacity_out == 0) return false;
    *data_out = slot->bytes;
    *capacity_out = ASTEROID_NET_FRAME_MAX;
    return true;
}

bool asteroid_netbuf_set_length(asteroid_netbuf_handle_t handle,
                                uint32_t length) {
    asteroid_netbuf_slot_t *slot = resolve(handle);
    if (slot == 0 || length > ASTEROID_NET_FRAME_MAX) return false;
    slot->length = (uint16_t)length;
    return true;
}

bool asteroid_netbuf_get_length(asteroid_netbuf_handle_t handle,
                                uint32_t *length_out) {
    asteroid_netbuf_slot_t *slot = resolve(handle);
    if (slot == 0 || length_out == 0) return false;
    *length_out = slot->length;
    return true;
}

bool asteroid_netbuf_release(asteroid_netbuf_handle_t handle) {
    asteroid_netbuf_slot_t *slot = resolve(handle);
    if (slot == 0) return false;
    slot->used = false;
    slot->length = 0U;
    ++slot->generation;
    if (slot->generation == 0U) slot->generation = 1U;
    return true;
}

uint32_t asteroid_netbuf_in_use(void) {
    uint32_t count = 0U;
    if (!pool_initialized) return 0U;
    for (uint32_t i = 0; i < ASTEROID_NETBUF_COUNT; ++i)
        if (pool[i].used) ++count;
    return count;
}
