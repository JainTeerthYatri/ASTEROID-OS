#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/netbuf.h>

int main(void) {
    asteroid_netbuf_handle_t handles[ASTEROID_NETBUF_COUNT];
    asteroid_netbuf_handle_t stale;
    uint8_t *data;
    uint32_t capacity, length;

    assert(!asteroid_netbuf_acquire(&handles[0]));
    asteroid_netbuf_init();
    assert(asteroid_netbuf_in_use() == 0U);
    for (uint32_t i = 0; i < ASTEROID_NETBUF_COUNT; ++i)
        assert(asteroid_netbuf_acquire(&handles[i]));
    assert(asteroid_netbuf_in_use() == ASTEROID_NETBUF_COUNT);
    asteroid_netbuf_init();
    assert(asteroid_netbuf_data(handles[0], &data, &capacity));
    assert(!asteroid_netbuf_acquire(&stale));
    assert(asteroid_netbuf_data(handles[0], &data, &capacity));
    assert(capacity == ASTEROID_NET_FRAME_MAX);
    data[0] = 0xA5U;
    assert(asteroid_netbuf_set_length(handles[0], capacity));
    assert(!asteroid_netbuf_set_length(handles[0], capacity + 1U));
    assert(asteroid_netbuf_get_length(handles[0], &length));
    assert(length == capacity);
    stale = handles[0];
    assert(asteroid_netbuf_release(handles[0]));
    assert(!asteroid_netbuf_data(stale, &data, &capacity));
    assert(!asteroid_netbuf_release(stale));
    assert(asteroid_netbuf_acquire(&handles[0]));
    assert(handles[0].generation != stale.generation);
    for (uint32_t i = 0; i < ASTEROID_NETBUF_COUNT; ++i)
        assert(asteroid_netbuf_release(handles[i]));
    assert(asteroid_netbuf_in_use() == 0U);
    assert(!asteroid_netbuf_get_length(handles[0], &length));
    puts("ASTEROID netbuf pool tests: PASS");
    return 0;
}
