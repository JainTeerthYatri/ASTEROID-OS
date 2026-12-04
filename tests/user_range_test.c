#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <asteroid/user_range.h>

int main(void) {
    uintptr_t result = 0;

    assert(asteroid_user_address_add(0x1000U, 0U, &result));
    assert(result == 0x1000U);
    assert(asteroid_user_address_add(0x1000U, 0xFFFU, &result));
    assert(result == 0x1FFFU);

    assert(!asteroid_user_address_add(0U, 0U, &result));
    assert(!asteroid_user_address_add((uintptr_t)ASTEROID_USER_ADDRESS_LIMIT,
                                      0U, &result));
    assert(!asteroid_user_address_add((uintptr_t)ASTEROID_USER_ADDRESS_LIMIT - 1U,
                                      1U, &result));
    assert(!asteroid_user_address_add(UINTPTR_MAX - 3U, 8U, &result));
    assert(!asteroid_user_address_add(0x1000U, 0U, NULL));

    /* The last valid byte is accepted, but the first byte outside user space
       and any addition that would cross the boundary are rejected. */
    assert(asteroid_user_address_add(
        (uintptr_t)ASTEROID_USER_ADDRESS_LIMIT - 2U, 1U, &result));
    assert(result == (uintptr_t)ASTEROID_USER_ADDRESS_LIMIT - 1U);
    assert(!asteroid_user_address_add(
        (uintptr_t)ASTEROID_USER_ADDRESS_LIMIT - 2U, 2U, &result));

    return 0;
}
