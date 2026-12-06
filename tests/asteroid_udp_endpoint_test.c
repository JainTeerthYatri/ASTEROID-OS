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
    const uint8_t payload[3] = {0xA5U,0x5AU,0x11U};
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
    puts("ASTEROID bounded UDP endpoint tests: PASS");
    return 0;
}
