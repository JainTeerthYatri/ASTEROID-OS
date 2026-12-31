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

uint64_t asteroid_timer_ticks(void) { return 100U; }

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

static void make_valid_ipv4(uint8_t *frame) {
    uint8_t *p = frame + 14U;
    p[0] = 0x45U;
    p[2] = 0U; p[3] = 32U;
    p[4] = 0x12U; p[5] = 0x34U;
    p[6] = 0x40U; p[7] = 0U;
    p[8] = 64U; p[9] = 17U;
    p[20] = 0x12U; p[21] = 0x34U;
    p[22] = 0U; p[23] = 53U;
    p[24] = 0U; p[25] = 12U;
    p[26] = 0U; p[27] = 0U;
    p[28] = 0xAAU; p[29] = 0xBBU; p[30] = 0xCCU; p[31] = 0xDDU;
    p[12] = 192U; p[13] = 168U; p[14] = 1U; p[15] = 2U;
    p[16] = 192U; p[17] = 168U; p[18] = 1U; p[19] = 1U;
    uint32_t sum = 0U;
    for (uint32_t i = 0; i < 20U; i += 2U)
        sum += ((uint32_t)p[i] << 8) | p[i + 1U];
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    uint16_t check = (uint16_t)~sum;
    p[10] = (uint8_t)(check >> 8);
    p[11] = (uint8_t)check;
}

static void make_valid_arp_request(uint32_t slot) {
    static const uint8_t mac[6] = {0x02U,0x11U,0x22U,0x33U,0x44U,0x55U};
    uint8_t *p = rx_frames[slot] + 14U;
    for (uint32_t i = 0; i < 6U; ++i) {
        rx_frames[slot][6U+i] = mac[i];
        p[8U+i] = mac[i];
    }
    p[1] = 1U; p[2] = 0x08U; p[3] = 0x00U;
    p[4] = 6U; p[5] = 4U; p[7] = 1U;
    p[14] = 192U; p[15] = 168U; p[16] = 1U; p[17] = 2U;
    p[24] = 192U; p[25] = 168U; p[26] = 1U; p[27] = 1U;
}

static void queue_frame(uint32_t slot, uint16_t ether_type, uint32_t length) {
    for (uint32_t i = 0; i < length && i < sizeof(rx_frames[slot]); ++i)
        rx_frames[slot][i] = 0U;
    rx_frames[slot][12] = (uint8_t)(ether_type >> 8);
    rx_frames[slot][13] = (uint8_t)ether_type;
    rx_frames[slot][0] = 0x02U;
    rx_frames[slot][6] = 0x02U;
    rx_lengths[slot] = length;
}


static void test_net_init_rejects_invalid_reconfiguration_atomically(void) {
    const uint8_t mac[6] = {0x02U,0x11U,0x22U,0x33U,0x44U,0x55U};
    const uint8_t valid_ip[4] = {192U,168U,1U,10U};
    const uint8_t valid_mask[4] = {255U,255U,255U,0U};
    const uint8_t multicast_ip[4] = {224U,0U,0U,1U};
    const uint8_t bad_mask[4] = {255U,0U,255U,0U};
    uint8_t observed_ip[4], observed_mask[4];

    assert(!asteroid_net_init(0, valid_ip, valid_mask));
    assert(asteroid_net_init(mac, valid_ip, valid_mask));
    assert(!asteroid_net_init(mac, multicast_ip, valid_mask));
    assert(asteroid_net_get_ipv4(observed_ip, observed_mask));
    for (uint32_t i = 0; i < 4U; ++i) {
        assert(observed_ip[i] == valid_ip[i]);
        assert(observed_mask[i] == valid_mask[i]);
    }
    assert(!asteroid_net_init(mac, valid_ip, bad_mask));
    assert(asteroid_net_get_ipv4(observed_ip, observed_mask));
    for (uint32_t i = 0; i < 4U; ++i) {
        assert(observed_ip[i] == valid_ip[i]);
        assert(observed_mask[i] == valid_mask[i]);
    }
}

int main(void) {
    test_net_init_rejects_invalid_reconfiguration_atomically();
    const uint8_t lookup_ip[4] = {192U,168U,1U,1U};
    uint8_t lookup_mac[6];
    assert(!asteroid_net_arp_lookup(0, lookup_mac));
    assert(!asteroid_net_arp_lookup(lookup_ip, 0));
    asteroid_net_stats_t stats;
    uint8_t outbound[60] = {0};
    outbound[0] = 0x02U; outbound[6] = 0x02U;
    outbound[12] = 0x08U;
    outbound[13] = 0x00U;
    make_valid_ipv4(outbound);

    asteroid_netbuf_init();
    asteroid_firewall_reset();
    device_ready = true;

    queue_frame(0U, ASTEROID_NET_ETHERTYPE_IPV4, 60U);
    queue_frame(1U, ASTEROID_NET_ETHERTYPE_ARP, 60U);
    make_valid_ipv4(rx_frames[0]);
    make_valid_arp_request(1U);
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
    make_valid_arp_request(0U);
    rx_index = 0U;
    rx_count = 1U;
    assert(asteroid_net_poll() == 1U);
    asteroid_net_get_stats(&stats);
    assert(stats.arp_valid == 2U);
    assert(stats.malformed_network == 0U);

    assert(asteroid_net_send(outbound, sizeof(outbound)) != 0);
    assert(tx_count == 0U);
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
        0xC0A80102U, 0xFFFFFFFFU, 0xC0A80101U, 0xFFFFFFFFU,
        17U, 0x1234U, 53U, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_net_send(outbound, sizeof(outbound)) == 0);
    assert(tx_count == 1U);
    outbound[36] = 0U; outbound[37] = 80U;
    assert(asteroid_net_send(outbound, sizeof(outbound)) != 0);
    outbound[36] = 0U; outbound[37] = 53U;
    outbound[24] ^= 0xFFU;
    assert(asteroid_net_send(outbound, sizeof(outbound)) != 0);
    outbound[24] ^= 0xFFU;

    assert(asteroid_net_send(outbound, 13U) != 0);
    asteroid_net_get_stats(&stats);
    assert(stats.transmitted == 1U);
    assert(stats.udp_valid == 4U);
    assert(stats.malformed_transport == 0U);
    assert(stats.transmit_dropped == 4U);
    assert(stats.malformed_network == 1U);
    assert(asteroid_netbuf_in_use() == 0U);

    const uint8_t destination_mac[6] = {0x02U,0xAAU,0xBBU,0xCCU,0xDDU,0xEEU};
    const uint8_t destination_ip[4] = {192U,168U,1U,2U};
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
        0xC0A8010AU, 0xFFFFFFFFU, 0xC0A80102U, 0xFFFFFFFFU,
        99U, 0U, 0U, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_net_send_ipv4(destination_mac, destination_ip,
                                  99U, 0, 0U) == 0);
    assert(tx_count == 2U);

    puts("ASTEROID network ingress/egress firewall path tests: PASS");
    return 0;
}
