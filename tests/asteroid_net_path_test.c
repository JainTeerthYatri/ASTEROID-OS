#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/e1000.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>
#include <asteroid/net.h>
#include <asteroid/netbuf.h>

static uint8_t rx_frames[4][64];
static uint32_t rx_lengths[4];
static uint32_t rx_count, rx_index;
static uint32_t tx_count;
static bool device_ready;

bool asteroid_e1000_receive(uint8_t *frame, uint32_t capacity,
                            uint32_t *length_out) {
    if (!device_ready || frame == 0 || length_out == 0 ||
        rx_index >= rx_count) return false;
    uint32_t length = rx_lengths[rx_index];
    if (length > capacity) { ++rx_index; return false; }
    for (uint32_t i = 0; i < length; ++i) frame[i] = rx_frames[rx_index][i];
    *length_out = length;
    ++rx_index;
    return true;
}

bool asteroid_e1000_transmit(const uint8_t *frame, uint32_t length) {
    if (!device_ready || frame == 0 || length == 0U ||
        length > ASTEROID_E1000_MAX_FRAME_SIZE) return false;
    ++tx_count;
    return true;
}

static void queue_frame(uint32_t slot, uint16_t ether_type, uint32_t length) {
    for (uint32_t i = 0; i < length && i < sizeof(rx_frames[slot]); ++i)
        rx_frames[slot][i] = 0U;
    rx_frames[slot][12] = (uint8_t)(ether_type >> 8);
    rx_frames[slot][13] = (uint8_t)ether_type;
    rx_lengths[slot] = length;
}

int main(void) {
    asteroid_net_stats_t stats;
    uint8_t outbound[60] = {0};
    outbound[12] = 0x08U;
    outbound[13] = 0x00U;

    asteroid_netbuf_init();
    asteroid_firewall_reset();
    device_ready = true;

    queue_frame(0U, ASTEROID_NET_ETHERTYPE_IPV4, 60U);
    queue_frame(1U, ASTEROID_NET_ETHERTYPE_ARP, 60U);
    rx_count = 2U;
    assert(asteroid_net_poll() == 2U);
    asteroid_net_get_stats(&stats);
    assert(stats.received == 2U);
    assert(stats.firewall_dropped == 2U);
    assert(stats.policy_allowed_unhandled == 0U);
    assert(asteroid_netbuf_in_use() == 0U);

    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
        ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW));
    queue_frame(0U, ASTEROID_NET_ETHERTYPE_ARP, 60U);
    rx_index = 0U;
    rx_count = 1U;
    assert(asteroid_net_poll() == 1U);
    asteroid_net_get_stats(&stats);
    assert(stats.policy_allowed_unhandled == 1U);

    assert(asteroid_net_send(outbound, sizeof(outbound)) != 0);
    assert(tx_count == 0U);
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
        ASTEROID_NET_ETHERTYPE_IPV4, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_net_send(outbound, sizeof(outbound)) == 0);
    assert(tx_count == 1U);

    assert(asteroid_net_send(outbound, 13U) != 0);
    asteroid_net_get_stats(&stats);
    assert(stats.transmitted == 1U);
    assert(stats.transmit_dropped == 2U);
    assert(asteroid_netbuf_in_use() == 0U);

    puts("ASTEROID network ingress/egress firewall path tests: PASS");
    return 0;
}
