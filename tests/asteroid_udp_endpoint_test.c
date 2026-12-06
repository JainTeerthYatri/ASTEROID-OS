#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/udp.h>

static uint32_t received_source;
static uint16_t received_port;
static uint32_t received_length;
static uint8_t received_first;
static uint32_t calls;

static void receive_datagram(uint32_t source, uint16_t port,
                             const uint8_t *payload, uint32_t length,
                             void *context) {
    uint32_t *marker = (uint32_t *)context;
    received_source = source;
    received_port = port;
    received_length = length;
    received_first = length != 0U ? payload[0] : 0U;
    ++*marker;
    ++calls;
}

int main(void) {
    uint32_t marker = 0U;
    const uint8_t source[4] = {192U,168U,1U,9U};
    uint8_t payload[3] = {0xA5U,0x5AU,0x11U};
    assert(!asteroid_udp_bind(0U, receive_datagram, &marker));
    assert(!asteroid_udp_bind(9000U, 0, &marker));
    assert(asteroid_udp_bind(9000U, receive_datagram, &marker));
    assert(!asteroid_udp_bind(9000U, receive_datagram, &marker));
    assert(!asteroid_udp_deliver(source, 40000U, 9001U, payload, sizeof(payload)));
    assert(asteroid_udp_deliver(source, 40000U, 9000U, payload, sizeof(payload)));
    assert(marker == 1U && calls == 1U);
    assert(received_source == 0xC0A80109U && received_port == 40000U);
    assert(received_length == sizeof(payload) && received_first == 0xA5U);
    assert(!asteroid_udp_deliver(source, 0U, 9000U, payload, sizeof(payload)));
    assert(!asteroid_udp_deliver(source, 40000U, 9000U, 0, 1U));
    assert(asteroid_udp_unbind(9000U));
    assert(!asteroid_udp_unbind(9000U));
    assert(!asteroid_udp_deliver(source, 40000U, 9000U, payload, sizeof(payload)));

    /* User-owned endpoints are PID-bound and use a fixed datagram queue. */
    assert(asteroid_udp_bind_process(42U, 9100U));
    assert(asteroid_udp_process_owns_port(42U, 9100U));
    assert(!asteroid_udp_process_owns_port(43U, 9100U));
    assert(!asteroid_udp_bind_process(43U, 9100U));
    for (uint32_t i = 0; i < ASTEROID_UDP_USER_QUEUE_DEPTH; ++i) {
        payload[0] = (uint8_t)i;
        assert(asteroid_udp_deliver(source, 41000U, 9100U, payload, sizeof(payload)));
    }
    assert(!asteroid_udp_deliver(source, 41000U, 9100U, payload, sizeof(payload)));
    asteroid_udp_user_datagram_t datagram;
    assert(asteroid_udp_receive_process(43U, &datagram) == -9);
    for (uint32_t i = 0; i < ASTEROID_UDP_USER_QUEUE_DEPTH; ++i) {
        assert(asteroid_udp_receive_process(42U, &datagram) == 0);
        assert(datagram.source_ipv4 == 0xC0A80109U);
        assert(datagram.source_port == 41000U);
        assert(datagram.payload_length == sizeof(payload));
        assert(datagram.payload[0] == (uint8_t)i);
    }
    assert(asteroid_udp_receive_process(42U, &datagram) == -11);
    assert(asteroid_udp_bind_process(42U, 9200U));
    assert(asteroid_udp_bind_process(42U, 9300U));
    assert(asteroid_udp_deliver(source, 42000U, 9300U, payload, sizeof(payload)));
    assert(asteroid_udp_receive_process(42U, &datagram) == 0);
    assert(datagram.source_port == 42000U && datagram.payload[0] == payload[0]);
    assert(!asteroid_udp_unbind_process(43U, 9100U));
    assert(asteroid_udp_unbind_process(42U, 9300U));
    assert(!asteroid_udp_process_owns_port(42U, 9300U));
    asteroid_udp_close_process(42U);
    assert(!asteroid_udp_process_owns_port(42U, 9100U));
    assert(asteroid_udp_receive_process(42U, &datagram) == -9);

    puts("ASTEROID bounded UDP endpoint tests: PASS");
    return 0;
}
