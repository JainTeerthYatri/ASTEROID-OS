#ifndef ASTEROID_USER_RANGE_H
#define ASTEROID_USER_RANGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ASTEROID currently uses the lower canonical half for user virtual memory. */
#define ASTEROID_USER_ADDRESS_LIMIT UINT64_C(0x0000800000000000)

/* Safely calculate base + offset for an untrusted user pointer. The result
 * must remain strictly below the user-address limit; overflow is rejected. */
static inline bool asteroid_user_address_add(uintptr_t base, size_t offset,
                                             uintptr_t *result) {
    if (result == NULL || (uint64_t)base >= ASTEROID_USER_ADDRESS_LIMIT ||
        (uint64_t)offset >= ASTEROID_USER_ADDRESS_LIMIT - (uint64_t)base)
        return false;
    *result = base + (uintptr_t)offset;
    return true;
}

#endif
