#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/e1000.h>
#include <asteroid/ethernet.h>
#include <asteroid/firewall.h>
#include <asteroid/net.h>
#include <asteroid/netbuf.h>
#include <asteroid/udp.h>

static const uint8_t local_mac[6] = {0x02U,0xAAU,0xBBU,0xCCU,0xDDU,0x01U};
static const uint8_t remote_mac[6] = {0x02U,0x11U,0x22U,0x33U,0x44U,0x55U};
static const uint8_t local_ip[4] = {10U,0U,2U,15U};
static const uint8_t remote_ip[4] = {10U,0U,2U,2U};
static uint8_t rx[4][128], tx[4][128];
static uint32_t rx_len[4], rx_count, rx_index, tx_count;
static uint32_t udp_calls, udp_source;
static uint16_t udp_source_port;
static uint8_t udp_first;
static uint32_t now_ticks = 100U;

uint64_t asteroid_timer_ticks(void) { return now_ticks; }

bool asteroid_e1000_receive(uint8_t *frame, uint32_t capacity,
                            uint32_t *length_out) {
    if (frame == 0 || length_out == 0 || rx_index >= rx_count) return false;
    uint32_t n = rx_len[rx_index];
    if (n > capacity) { ++rx_index; return false; }
    for (uint32_t i = 0; i < n; ++i) frame[i] = rx[rx_index][i];
    *length_out = n;
    ++rx_index;
    return true;
}

bool asteroid_e1000_transmit(const uint8_t *frame, uint32_t length) {
    if (frame == 0 || length > sizeof(tx[0]) || tx_count >= 8U) return false;
    for (uint32_t i = 0; i < length; ++i) tx[tx_count][i] = frame[i];
    ++tx_count;
    return true;
}

static uint16_t checksum(const uint8_t *p, uint32_t n) {
    uint32_t sum = 0U, i = 0U;
    for (; i + 1U < n; i += 2U) {
        sum += ((uint32_t)p[i] << 8) | p[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    if (i < n) sum += (uint32_t)p[i] << 8;
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}

static void make_ipv4(uint8_t *frame, uint8_t protocol,
                      const uint8_t *payload, uint16_t payload_len) {
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = local_mac[i];
        frame[6U+i] = remote_mac[i];
    }
    put16(frame + 12U, ASTEROID_NET_ETHERTYPE_IPV4);
    uint8_t *ip = frame + 14U;
    ip[0] = 0x45U; put16(ip + 2U, (uint16_t)(20U + payload_len));
    put16(ip + 4U, 0x1234U); put16(ip + 6U, 0U);
    ip[8] = 64U; ip[9] = protocol; ip[10] = ip[11] = 0U;
    for (uint32_t i = 0; i < 4U; ++i) {
        ip[12U+i] = remote_ip[i]; ip[16U+i] = local_ip[i];
    }
    put16(ip + 10U, checksum(ip, 20U));
    for (uint32_t i = 0; i < payload_len; ++i) ip[20U+i] = payload[i];
}

static void queue(const uint8_t *frame, uint32_t length) {
    assert(rx_count < 4U && length <= sizeof(rx[0]));
    for (uint32_t i = 0; i < length; ++i) rx[rx_count][i] = frame[i];
    rx_len[rx_count] = length;
    ++rx_count;
}

static void udp_receive(uint32_t source, uint16_t source_port,
                        const uint8_t *payload, uint32_t length, void *context) {
    (void)context;
    ++udp_calls;
    udp_source = source;
    udp_source_port = source_port;
    udp_first = length != 0U ? payload[0] : 0U;
}

static void test_arp_reply(void) {
    assert(asteroid_net_arp_request(0x0A000202U) == 0);
    assert(tx_count == 1U);
    assert(tx[0][12] == 0x08U && tx[0][13] == 0x06U);
    assert(tx[0][20] == 0U && tx[0][21] == 1U);

    uint8_t frame[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = local_mac[i];
        frame[6U+i] = remote_mac[i];
    }
    put16(frame + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *a = frame + 14U;
    put16(a, 1U); put16(a+2U, 0x0800U); a[4] = 6U; a[5] = 4U;
    put16(a+6U, 2U);
    for (uint32_t i = 0; i < 6U; ++i) {
        a[8U+i] = remote_mac[i];
        a[18U+i] = local_mac[i];
    }
    for (uint32_t i = 0; i < 4U; ++i) {
        a[14U+i] = remote_ip[i];
        a[24U+i] = local_ip[i];
    }
    queue(frame, sizeof(frame));
    assert(asteroid_net_poll() == 1U);
    assert(tx_count == 1U);
    uint8_t found[6];
    assert(asteroid_net_arp_lookup(remote_ip, found));
    for (uint32_t i = 0; i < 6U; ++i) assert(found[i] == remote_mac[i]);
}

static void test_arp_cache_conflict(void) {
    const uint8_t spoof_mac[6] = {0x02U,0x66U,0x77U,0x88U,0x99U,0xAAU};
    uint8_t frame[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        frame[i] = local_mac[i];
        frame[6U+i] = spoof_mac[i];
    }
    put16(frame + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *a = frame + 14U;
    put16(a, 1U); put16(a+2U, 0x0800U); a[4] = 6U; a[5] = 4U;
    put16(a+6U, 2U);
    for (uint32_t i = 0; i < 6U; ++i) {
        a[8U+i] = spoof_mac[i];
        a[18U+i] = local_mac[i];
    }
    for (uint32_t i = 0; i < 4U; ++i) {
        a[14U+i] = remote_ip[i];
        a[24U+i] = local_ip[i];
    }
    queue(frame, sizeof(frame));
    assert(asteroid_net_poll() == 1U);
    uint8_t cached[6];
    assert(asteroid_net_arp_lookup(remote_ip, cached));
    for (uint32_t i = 0; i < 6U; ++i) assert(cached[i] == remote_mac[i]);
    const uint8_t unlearned_ip[4] = {10U,0U,2U,3U};
    uint8_t unsolicited[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        unsolicited[i] = local_mac[i];
        unsolicited[6U+i] = spoof_mac[i];
    }
    put16(unsolicited + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *u = unsolicited + 14U;
    put16(u, 1U); put16(u+2U, 0x0800U); u[4] = 6U; u[5] = 4U;
    put16(u+6U, 2U);
    for (uint32_t i = 0; i < 6U; ++i) {
        u[8U+i] = spoof_mac[i];
        u[18U+i] = local_mac[i];
    }
    for (uint32_t i = 0; i < 4U; ++i) {
        u[14U+i] = unlearned_ip[i];
        u[24U+i] = local_ip[i];
    }
    queue(unsolicited, sizeof(unsolicited));
    assert(asteroid_net_poll() == 1U);
    assert(!asteroid_net_arp_lookup(unlearned_ip, cached));
    asteroid_net_stats_t stats;
    asteroid_net_get_stats(&stats);
    assert(stats.arp_conflicts == 1U);
    assert(stats.arp_unsolicited == 1U);

    /* An ARP request is answered but never trusted as a cache-learning event. */
    uint8_t request[42] = {0};
    for (uint32_t i = 0; i < 6U; ++i) {
        request[i] = 0xFFU;
        request[6U+i] = spoof_mac[i];
    }
    put16(request + 12U, ASTEROID_NET_ETHERTYPE_ARP);
    uint8_t *r = request + 14U;
    put16(r, 1U); put16(r+2U, 0x0800U); r[4] = 6U; r[5] = 4U;
    put16(r+6U, 1U);
    for (uint32_t i = 0; i < 6U; ++i) r[8U+i] = spoof_mac[i];
    for (uint32_t i = 0; i < 4U; ++i) {
        r[14U+i] = unlearned_ip[i];
        r[24U+i] = local_ip[i];
    }
    queue(request, sizeof(request));
    assert(asteroid_net_poll() == 1U);
    assert(tx_count == 2U);
    assert(tx[1][20] == 0U && tx[1][21] == 2U);
    assert(!asteroid_net_arp_lookup(unlearned_ip, cached));
}

static void test_icmp_echo(void) {
    uint8_t icmp[12] = {8U,0U,0U,0U,0x12U,0x34U,0U,1U,0xAAU,0xBBU,0xCCU,0xDDU};
    put16(icmp + 2U, checksum(icmp, sizeof(icmp)));
    uint8_t frame[46] = {0};
    make_ipv4(frame, 1U, icmp, sizeof(icmp));
    queue(frame, sizeof(frame));
    assert(asteroid_net_poll() == 1U);
    assert(tx_count == 3U);
    assert(tx[2][12] == 0x08U && tx[2][13] == 0x00U);
    assert(tx[2][14U+9U] == 1U && tx[2][14U+20U] == 0U);
    for (uint32_t i = 0; i < 4U; ++i) {
        assert(tx[1][14U+12U+i] == local_ip[i]);
        assert(tx[1][14U+16U+i] == remote_ip[i]);
    }
}

static void test_udp_delivery(void) {
    uint8_t udp[11] = {0x9CU,0x40U,0x23U,0x28U,0U,11U,0U,0U,0x5AU,0xA5U,0x11U};
    uint8_t frame[45] = {0};
    assert(asteroid_udp_bind(9000U, udp_receive, 0));
    make_ipv4(frame, 17U, udp, sizeof(udp));
    queue(frame, sizeof(frame));
    assert(asteroid_net_poll() == 1U);
    assert(udp_calls == 1U && udp_source == 0x0A000202U);
    assert(udp_source_port == 40000U && udp_first == 0x5AU);
    assert(asteroid_udp_unbind(9000U));

    const uint8_t outbound_payload[3] = {0xD1U,0xD2U,0xD3U};
    assert(asteroid_net_udp_send(50000U, 0x0A000202U, 53U,
        outbound_payload, sizeof(outbound_payload)) == 0);
    assert(tx_count == 4U);
    assert(tx[3][12] == 0x08U && tx[3][13] == 0x00U);
    assert(tx[3][14U+9U] == 17U);
    assert(tx[3][14U+20U] == (uint8_t)(50000U >> 8));
    assert(tx[3][14U+21U] == (uint8_t)50000U);
    assert(tx[3][14U+22U] == 0U && tx[3][14U+23U] == 53U);
    assert(tx[3][14U+28U] == 0xD1U && tx[3][14U+29U] == 0xD2U &&
           tx[3][14U+30U] == 0xD3U);
    assert(asteroid_net_udp_send(50000U, 0x0A000203U, 53U,
        outbound_payload, sizeof(outbound_payload)) == -11);
    assert(tx_count == 5U);
    assert(tx[4][12] == 0x08U && tx[4][13] == 0x06U);
}

int main(void) {
    asteroid_netbuf_init();
    asteroid_firewall_reset();
    assert(asteroid_net_init(local_mac, local_ip,
        (const uint8_t[4]){255U,255U,255U,0U}));
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_INGRESS,
        ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_add_rule(ASTEROID_FIREWALL_EGRESS,
        ASTEROID_NET_ETHERTYPE_ARP, ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
        0U,0U,0U,0U,1U,0U,0U,ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
        0U,0U,0U,0U,1U,0U,0U,ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_INGRESS,
        0U,0U,0U,0U,17U,0U,0U,ASTEROID_FIREWALL_ALLOW));
    assert(asteroid_firewall_add_ipv4_rule(ASTEROID_FIREWALL_EGRESS,
        0U,0U,0U,0U,17U,0U,0U,ASTEROID_FIREWALL_ALLOW));
    test_arp_reply();
    test_arp_cache_conflict();
    test_icmp_echo();
    test_udp_delivery();
    assert(asteroid_netbuf_in_use() == 0U);
    puts("ASTEROID ARP/IPv4/ICMP/UDP delivery tests: PASS");
    return 0;
}
