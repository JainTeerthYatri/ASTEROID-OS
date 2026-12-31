#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <asteroid/arp.h>
#include <asteroid/ipv4.h>
#include <asteroid/ethernet.h>

static void test_ethernet_vlan(void) {
    uint8_t frame[18] = {0};
    asteroid_ethernet_frame_t parsed;
    frame[0] = 0x02U; frame[6] = 0x02U;
    frame[12] = 0x81U; frame[13] = 0x00U;
    frame[14] = 0x00U; frame[15] = 0x01U;
    frame[16] = 0x08U; frame[17] = 0x00U;
    assert(asteroid_ethernet_parse(frame, sizeof(frame), &parsed));
    assert(parsed.tagged && parsed.vlan_id == 1U &&
           parsed.ether_type == ASTEROID_NET_ETHERTYPE_IPV4);
    frame[14] = 0x0FU; frame[15] = 0xFFU;
    assert(!asteroid_ethernet_parse(frame, sizeof(frame), &parsed));
}



static uint16_t checksum(const uint8_t *p, uint32_t n) {
    uint32_t sum = 0U;
    for (uint32_t i = 0; i < n; i += 2U) {
        sum += ((uint32_t)p[i] << 8) | p[i + 1U];
        sum = (sum & 0xFFFFU) + (sum >> 16);
    }
    sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)~sum;
}

static void make_ipv4(uint8_t p[20]) {
    for (uint32_t i = 0; i < 20U; ++i) p[i] = 0U;
    p[0] = 0x45U;
    p[2] = 0U; p[3] = 20U;
    p[4] = 0x12U; p[5] = 0x34U;
    p[6] = 0x40U; p[7] = 0U;
    p[8] = 64U; p[9] = 17U;
    p[12] = 192U; p[13] = 168U; p[14] = 1U; p[15] = 2U;
    p[16] = 192U; p[17] = 168U; p[18] = 1U; p[19] = 1U;
    uint16_t sum = checksum(p, 20U);
    p[10] = (uint8_t)(sum >> 8);
    p[11] = (uint8_t)sum;
}

static void test_arp(void) {
    const uint8_t mac[6] = {0x02U,0x11U,0x22U,0x33U,0x44U,0x55U};
    uint8_t arp[28] = {0};
    asteroid_arp_packet_t parsed;
    arp[1] = 1U; arp[2] = 0x08U; arp[3] = 0x00U;
    arp[4] = 6U; arp[5] = 4U; arp[7] = 1U;
    for (uint32_t i = 0; i < 6U; ++i) arp[8U+i] = mac[i];
    arp[14] = 192U; arp[15] = 168U; arp[16] = 1U; arp[17] = 2U;
    arp[24] = 192U; arp[25] = 168U; arp[26] = 1U; arp[27] = 1U;
    assert(asteroid_arp_parse(arp, sizeof(arp), mac, &parsed));
    assert(parsed.operation == 1U && parsed.sender_protocol[3] == 2U);
    assert(!asteroid_arp_parse(arp, 27U, mac, &parsed));
    assert(!asteroid_arp_parse(arp, sizeof(arp), (const uint8_t[6]){1,0,0,0,0,1}, &parsed));
    arp[5] = 16U;
    assert(!asteroid_arp_parse(arp, sizeof(arp), mac, &parsed));
    arp[5] = 4U; arp[7] = 3U;
    assert(!asteroid_arp_parse(arp, sizeof(arp), mac, &parsed));
    arp[7] = 2U;
    assert(!asteroid_arp_parse(arp, sizeof(arp), mac, &parsed));
}

static void test_ipv4(void) {
    uint8_t ip[24] = {0};
    asteroid_ipv4_packet_t parsed;
    make_ipv4(ip);
    assert(asteroid_ipv4_parse(ip, 20U, &parsed));
    assert(parsed.total_length == 20U && parsed.ttl == 64U &&
           parsed.protocol == 17U && parsed.source[3] == 2U);
    assert(!asteroid_ipv4_parse(ip, 19U, &parsed));
    ip[0] = 0x46U;
    assert(!asteroid_ipv4_parse(ip, 20U, &parsed));
    make_ipv4(ip); ip[3] = 19U;
    assert(!asteroid_ipv4_parse(ip, 20U, &parsed));
    make_ipv4(ip); ip[8] = 0U;
    assert(!asteroid_ipv4_parse(ip, 20U, &parsed));
    make_ipv4(ip); ip[6] = 0x20U; ip[10] = 0U; ip[11] = 0U;
    uint16_t sum = checksum(ip, 20U);
    ip[10] = (uint8_t)(sum >> 8); ip[11] = (uint8_t)sum;
    assert(!asteroid_ipv4_parse(ip, 20U, &parsed));
    make_ipv4(ip); ip[10] ^= 0xFFU;
    assert(!asteroid_ipv4_parse(ip, 20U, &parsed));
}

int main(void) {
    test_ethernet_vlan();
    test_arp();
    test_ipv4();
    puts("ASTEROID ARP and IPv4 parser tests: PASS");
    return 0;
}
